// NEOTKO_NEOTOWER_TAG s205-5b.3a — fork-owned dispatch, extracted VERBATIM from
// GCode.cpp WipeTowerIntegration::tool_change() (the NeoTower real-layer dispatch
// branches). Behaviour-preserving move: the keyed get_tcr lookup, the get_tcr-MISS
// planned-slot fallback, the s136 realign guard, the s160b Z-crash guard and the
// s205-5b.2b shadow records are IDENTICAL to their previous inline form — only their
// physical location changed, from GCode.cpp (upstream-shared) into this fork-owned
// translation unit. The two mirrors (non-BBL append_tcr2 / BBL append_tcr) are kept
// as SEPARATE methods on purpose (NOT unified behind a flag): they differ subtly and
// a "clever" merge is exactly where a divergence bug would be born. See §8.5 of
// docs/FUTURE/NEOTOWER_REFACTOR_PLAN.md. Sublayer-prime dispatch, structural
// (get_finish_layer) dispatch and the stock (non-NeoTower) else branches stay in
// GCode.cpp — they are either already Z-keyed (structural) or upstream code.

#include "GCode.hpp"           // WipeTowerIntegration, GCode, NeoTower (via GCode.hpp)
#include "ColorStitch.hpp" // NEOTKO_LOG / NeoDebug (brings <limits>)
#include "libslic3r/format.hpp" // NEOTKO_NEOTOWER_TAG 18-nov — Slic3r::format en append_tcr2_neo

#include <algorithm>
#include <string>
#include <optional>
#include <cstdlib>             // NEOTKO_NEOTOWER_TAG s240b — getenv del interruptor A/B
#include <boost/log/trivial.hpp> // NEOTKO_NEOTOWER_TAG s205-5b.3b — structural/orphan warnings

namespace Slic3r {

// Optional private tower type: every EMITTED TCR goes through NeoTower::private_place, which
// may return it with another emission Z (tcr.priv_z). It happens here, at emission, because
// GCode does not emit exactly the plan (repeats / unemitted slots). NeoTower / Classic: the
// same TCR and the caller's Z, untouched.
struct PrivEmit { WipeTower::ToolChangeResult tcr; double z; };
static PrivEmit priv_place(const NeoTower* nt, const GCode& gcodegen, const WipeTower::ToolChangeResult& tcr, double z)
{
    if (nt == nullptr || !NeoTower::is_private_tower(gcodegen.config()))
        return { tcr, z };
    PrivEmit e{ nt->private_place(tcr), z };
    if (e.tcr.priv_z >= 0.f)
        e.z = double(e.tcr.priv_z) + gcodegen.config().z_offset.value;
    return e;
}
#define PRIV_APPEND(fn, TCR, ID, Z) \
    ([&]() { const PrivEmit _pv = priv_place(gcodegen.m_neo_tower, gcodegen, (TCR), (Z)); return fn(gcodegen, _pv.tcr, (ID), _pv.z); }())

// ---------------------------------------------------------------------------
// dispatch_neotower_real_layer_tc — non-BBL real-layer toolchange dispatch.
// Verbatim extraction of the `if (m_neo_tower != nullptr)` branch that used to live
// inline in tool_change() (non-BBL path, append_tcr2). Caller guards on m_neo_tower
// and sets m_last_wipe_tower_print_z after this returns, exactly as before.
// ---------------------------------------------------------------------------
std::string WipeTowerIntegration::dispatch_neotower_real_layer_tc(
    GCode& gcodegen, int extruder_id, double wipe_tower_z)
{
    std::string gcode;
    // NEOTKO_NEOTOWER_TAG s357 — "mixed group" overflow (see tool_change): GCode asks for one more
    // toolchange than this plan layer holds. The plan has it, filed under a neighbouring sublayer
    // plane of the same group: find it by tool pair, nearest in Z, and emit it here. Nothing found
    // = a direct toolchange without purge (logged as an error), never an aborted export.
    if (!(size_t(m_tool_change_idx) < m_tool_changes[m_layer_idx].size())) {
        const size_t cur = gcodegen.writer().extruder() ? gcodegen.writer().extruder()->id() : (size_t)extruder_id;
        const float  ref_z = m_tool_changes[m_layer_idx].empty()
            ? float(gcodegen.writer().get_position().z() - gcodegen.config().z_offset.value)
            : (float)m_tool_changes[m_layer_idx].back().print_z;
        const WipeTower::ToolChangeResult* found = nullptr;
        float best = 0.05f;   // same Sandwich group: planes a few microns apart
        for (int li = std::max(0, m_layer_idx - 1); li < (int)m_tool_changes.size() && li <= m_layer_idx + 3; ++li)
            for (const WipeTower::ToolChangeResult& c : m_tool_changes[li])
                if (c.initial_tool == (int)cur && c.new_tool == extruder_id && c.initial_tool != c.new_tool) {
                    const float dz = std::abs(c.print_z - ref_z);
                    if (dz < best) { best = dz; found = &c; }
                }
        if (found != nullptr) {
            NEOTKO_LOG(WIPETOWER, "WT_OVERFLOW_HIT layer=" << m_layer_idx << " tc_idx=" << m_tool_change_idx
                << " ref_z=" << ref_z << " cur=T" << cur << " req=T" << extruder_id
                << " -> planned at z=" << found->print_z << " (mixed group: emitted one plane early)");
            auto keyed = gcodegen.m_neo_tower->get_tcr(found->print_z, cur, (size_t)extruder_id);
            const WipeTower::ToolChangeResult& use = keyed ? *keyed : *found;
            double emit_z = wipe_tower_z;
            if (wipe_tower_z >= 0. && use.print_z > ref_z + NeoTowerZ::Z_EPS_PLAN)
                emit_z = wipe_tower_z + ((double)use.print_z - (double)ref_z);
            return PRIV_APPEND(append_tcr2_route, use, extruder_id, emit_z);
        }
        NEOTKO_LOG(WIPETOWER, "WT_OVERFLOW_MISS layer=" << m_layer_idx << " tc_idx=" << m_tool_change_idx
            << " ref_z=" << ref_z << " cur=T" << cur << " req=T" << extruder_id
            << " NO planned TCR nearby — direct toolchange WITHOUT purge ← ERROR");
        return gcodegen.set_extruder((unsigned int)extruder_id, gcodegen.writer().get_position().z());
    }
    const float  layer_z  = (float)m_tool_changes[m_layer_idx][m_tool_change_idx].print_z;
    const size_t cur_tool = gcodegen.writer().extruder()
                            ? gcodegen.writer().extruder()->id()
                            : (size_t)extruder_id;
    auto      tcr_opt  = gcodegen.m_neo_tower->get_tcr(layer_z, cur_tool, (size_t)extruder_id);
    const int slot_idx = m_tool_change_idx;
    ++m_tool_change_idx; // always advance — keeps bounds in sync
    // NEOTKO s136-dbg — emission-order trace (behavior-neutral). Captures the
    // real (cur→req) toolchange order GCode requests for each real layer +
    // whether NeoTower's plan has a matching TCR (get_tcr HIT) or the dispatch
    // falls back to the planned slot (MISS → crash candidate). Compare against
    // SINGLE_TOOL_PROBE (plan entries) to localize plan↔emission divergence.
    NEOTKO_LOG(WIPETOWER, "WT_EMIT_TRACE layer=" << m_layer_idx
        << " z=" << layer_z << " slot_idx=" << slot_idx
        << " cur=T" << cur_tool << " req=T" << extruder_id
        << " get_tcr=" << (tcr_opt ? "HIT" : "MISS")
        << (tcr_opt ? (" tcr=T" + std::to_string(tcr_opt->initial_tool)
                       + "->T" + std::to_string(tcr_opt->new_tool))
                    : std::string())
        << " plan_slot=" << ((slot_idx >= 0 && slot_idx < (int)m_tool_changes[m_layer_idx].size())
            ? ("T" + std::to_string(m_tool_changes[m_layer_idx][slot_idx].initial_tool)
               + "->T" + std::to_string(m_tool_changes[m_layer_idx][slot_idx].new_tool))
            : std::string("none")));
    if (tcr_opt) {
        // s104-z plane-realign: a fused/redirected TCR prints at ITS plane,
        // not the requesting layer's z (no-op for plain multitool where
        // tcr.print_z ≈ layer_z).
        // NEOTKO_NEOTOWER_TAG s160b — Z-crash guard. The realign assumes
        // wipe_tower_z is a real plane. With wipe_tower_no_sparse_layers OFF,
        // wipe_tower_z stays the -1 sparse sentinel (append_tcr2:800 resolves
        // it to current_z). Adding (tcr.print_z - layer_z) to -1 produces a
        // bogus negative z (e.g. -1 + 0.2 = -0.8) that slips past the `z==-1`
        // guard → physical G1 Z-0.8 (bed crash). The Bottom-Surface tool
        // sequence triggers this by HITting a higher-plane TCR (get_tcr
        // returns a layer-N+1 slot for a layer-N request). Only realign off a
        // real base plane; the sentinel keeps stock sparse-layer semantics.
        // Verified by ZTRACE/WT_EMIT_TRACE: all 10 [NEG_Z_CRASH] rows are
        // ?→T3 realign HITs with wipe_tower_z==-1. s160 (the no_sparse branch
        // override) did not cover this sentinel path.
        double emit_z = wipe_tower_z;
        if (wipe_tower_z >= 0. && tcr_opt->print_z > layer_z + NeoTowerZ::Z_EPS_PLAN)
            emit_z = wipe_tower_z + ((double)tcr_opt->print_z - (double)layer_z);
        gcode += PRIV_APPEND(append_tcr2_route, *tcr_opt, extruder_id, emit_z);
    } else if (slot_idx >= 0 && slot_idx < (int)m_tool_changes[m_layer_idx].size()) {
        // get_tcr MISS → planned slot. Identity-request guard (fork s104):
        // for an identity request (cur==req) only emit the slot when it IS
        // that layer's identity/structural TCR; never emit a real-TC slot
        // for an identity visit (would purge with the wrong tool pair).
        const auto& fb           = m_tool_changes[m_layer_idx][slot_idx];
        const bool  identity_req = (cur_tool == (size_t)extruder_id);
        if (identity_req) {
            if (fb.initial_tool == fb.new_tool && (int)fb.new_tool == extruder_id) {
                gcode += PRIV_APPEND(append_tcr2_route, fb, extruder_id, wipe_tower_z);
                // NEOTKO_NEOTOWER_TAG s205-5b.2b — shadow the identity/structural
                // fallback emission (finish channel; structural slot is si=0).
                gcodegen.m_neo_tower->record_shadow_slot(false, /*from_finish=*/true, (size_t)m_layer_idx, 0);
            }
        } else if ((int)fb.new_tool == extruder_id) {
            gcode += PRIV_APPEND(append_tcr2_route, fb, extruder_id, wipe_tower_z);
            // NEOTKO_NEOTOWER_TAG s205-5b.2b — shadow the non-identity planned-slot
            // fallback emission (tcr channel, physical slot actually emitted).
            gcodegen.m_neo_tower->record_shadow_slot(false, /*from_finish=*/false, (size_t)m_layer_idx, (size_t)slot_idx);
        } else {
            // NEOTKO s136 — plan↔emisión rotation divergence guard. Local-Z
            // sublayer groups emit via LocalZOrderOptimizer::order_bucket_extruders
            // (ending on the tool shared with the next group), but NeoTower planned
            // the real layer via the *sandwich* mirror order_sublayers_by_tool_
            // windowed → it rotated to a different entry tool, so the positional
            // slot is the wrong tool (e.g. req=T1 but slot is T1->T0) and append_tcr2
            // throws "unexpected toolchange". The stock (non-NeoTower) path already
            // realigns by tool (realign_nominal_toolchange_idx); the NeoTower path
            // did not. Mirror that graceful realign: emit a planned TCR whose
            // new_tool == request so the tower purges to the correct tool instead of
            // crashing. NOTE: this is the crash guard / parity fix; the root fix
            // (NeoTower predicting the local-z group exit the same way emission does)
            // is tracked separately.
            auto it = std::find_if(
                m_tool_changes[m_layer_idx].begin(), m_tool_changes[m_layer_idx].end(),
                [&](const WipeTower::ToolChangeResult& c) { return (int)c.new_tool == extruder_id; });
            if (it != m_tool_changes[m_layer_idx].end()) {
                NEOTKO_LOG(WIPETOWER, "WT_REALIGN_MISS layer=" << m_layer_idx
                    << " req=T" << extruder_id
                    << " slot=T" << fb.initial_tool << "->T" << fb.new_tool
                    << " realigned=T" << it->initial_tool << "->T" << it->new_tool);
                gcode += PRIV_APPEND(append_tcr2_route, *it, extruder_id, wipe_tower_z);
                // NEOTKO_NEOTOWER_TAG s205-5b.2b — shadow the realign emission
                // (physical slot found = distance from layer's slot 0).
                gcodegen.m_neo_tower->record_shadow_slot(false, /*from_finish=*/false,
                    (size_t)m_layer_idx, (size_t)std::distance(m_tool_changes[m_layer_idx].begin(), it));
            } else {
                NEOTKO_LOG(WIPETOWER, "WT_REALIGN_MISS layer=" << m_layer_idx
                    << " req=T" << extruder_id
                    << " NO matching planned TCR — skipping tower purge (no crash)");
            }
        }
    }
    return gcode;
}

// ---------------------------------------------------------------------------
// dispatch_neotower_real_layer_tc_bbl — BBL real-layer toolchange dispatch.
// Verbatim extraction of the BBL mirror branch (append_tcr). Kept SEPARATE from the
// non-BBL method above by design (§8.5): the two differ (append_tcr vs append_tcr2,
// the fallback structure) and must not be merged behind a flag.
// ---------------------------------------------------------------------------
std::string WipeTowerIntegration::dispatch_neotower_real_layer_tc_bbl(
    GCode& gcodegen, int extruder_id, double wipe_tower_z)
{
    std::string gcode;
    const float  layer_z  = (float)m_tool_changes[m_layer_idx][m_tool_change_idx].print_z;
    const size_t cur_tool = gcodegen.writer().extruder()
                            ? gcodegen.writer().extruder()->id()
                            : (size_t)extruder_id;
    auto      tcr_opt  = gcodegen.m_neo_tower->get_tcr(layer_z, cur_tool, (size_t)extruder_id);
    const int slot_idx = m_tool_change_idx;
    ++m_tool_change_idx; // always advance — keeps bounds in sync
    if (tcr_opt) {
        // NEOTKO_NEOTOWER_TAG s160b — Z-crash guard (BBL mirror of the non-BBL
        // branch above). Same -1 sparse sentinel → -0.8 → G1 Z-neg crash. Only
        // realign off a real base plane; the sentinel keeps stock semantics.
        double emit_z = wipe_tower_z;
        if (wipe_tower_z >= 0. && tcr_opt->print_z > layer_z + NeoTowerZ::Z_EPS_PLAN)
            emit_z = wipe_tower_z + ((double)tcr_opt->print_z - (double)layer_z);
        gcode += PRIV_APPEND(append_tcr, *tcr_opt, extruder_id, emit_z);
    } else if (slot_idx >= 0 && slot_idx < (int)m_tool_changes[m_layer_idx].size()) {
        const auto& fb           = m_tool_changes[m_layer_idx][slot_idx];
        const bool  identity_req = (cur_tool == (size_t)extruder_id);
        const bool  is_structural = (fb.initial_tool == fb.new_tool && (int)fb.new_tool == extruder_id);
        if (!identity_req || is_structural) {
            gcode += PRIV_APPEND(append_tcr, fb, extruder_id, wipe_tower_z);
            // NEOTKO_NEOTOWER_TAG s205-5b.2b — shadow the BBL planned-slot fallback
            // (mirror of the non-BBL branch): identity→structural finish slot (si=0),
            // non-identity→physical tcr slot actually emitted.
            if (identity_req) // is_structural true here
                gcodegen.m_neo_tower->record_shadow_slot(false, /*from_finish=*/true, (size_t)m_layer_idx, 0);
            else
                gcodegen.m_neo_tower->record_shadow_slot(false, /*from_finish=*/false, (size_t)m_layer_idx, (size_t)slot_idx);
        }
    }
    return gcode;
}

// ---------------------------------------------------------------------------
// dispatch_neotower_structural_tc — non-BBL structural finish-layer dispatch.
// Verbatim extraction of the `if (m_neo_tower != nullptr)` structural block that used
// to live inline in tool_change() (non-BBL, append_tcr2). The original did
// `gcode += append_tcr2(...); return gcode;` where `gcode` was provably empty at that
// point, so returning the append_tcr2 string directly is byte-identical. Engaged
// optional = caller returns it from tool_change; nullopt = fall through to ignore_sparse.
// ---------------------------------------------------------------------------
std::optional<std::string> WipeTowerIntegration::dispatch_neotower_structural_tc(
    GCode& gcodegen, int extruder_id)
{
    float layer_z = (float)m_tool_changes[m_layer_idx].front().print_z;
    auto struct_tcr = gcodegen.m_neo_tower->get_finish_layer(layer_z);
    if (struct_tcr) {
        NEOTKO_LOG(WIPETOWER, "TOOL_CHANGE_nonBBL structural: layer="
            << m_layer_idx << " z=" << layer_z);
        std::string gcode = PRIV_APPEND(append_tcr2_route, *struct_tcr, extruder_id, (double)layer_z);
        ++m_tool_change_idx;
        m_last_wipe_tower_print_z = layer_z;
        return gcode;
    }
    // NeoTower active but no structural TCR → fall to suppress.
    BOOST_LOG_TRIVIAL(warning)
        << "[NeoTower] no structural TCR for layer=" << m_layer_idx
        << " z=" << layer_z << " falling back to ignore_sparse";
    return std::nullopt;
}

// ---------------------------------------------------------------------------
// dispatch_neotower_structural_tc_bbl — BBL structural finish-layer dispatch.
// BBL mirror (append_tcr). Kept SEPARATE from the non-BBL method above by design (§8.5).
// ---------------------------------------------------------------------------
std::optional<std::string> WipeTowerIntegration::dispatch_neotower_structural_tc_bbl(
    GCode& gcodegen, int extruder_id)
{
    float layer_z = (float)m_tool_changes[m_layer_idx].front().print_z;
    auto struct_tcr = gcodegen.m_neo_tower->get_finish_layer(layer_z);
    if (struct_tcr) {
        NEOTKO_LOG(WIPETOWER, "TOOL_CHANGE_BBL structural: layer="
            << m_layer_idx << " z=" << layer_z);
        std::string gcode = PRIV_APPEND(append_tcr, *struct_tcr, extruder_id, (double)layer_z);
        ++m_tool_change_idx;
        m_last_wipe_tower_print_z = layer_z;
        return gcode;
    }
    BOOST_LOG_TRIVIAL(warning)
        << "[NeoTower] BBL no structural TCR for layer=" << m_layer_idx
        << " z=" << layer_z << " falling back to ignore_sparse";
    return std::nullopt;
}

// ---------------------------------------------------------------------------
// emit_sublayer_plane_structural_finish — NEOTKO_NEOTOWER_TAG s240. FIX de la familia A.
//
// EL BUG (§29.7): un plano de sublayer sólo toca la torre a través de `_mp_toolchange`, que
// abre con `if (!m_writer.need_toolchange(t)) return;`. Si el writer ya está en el tool del
// plano no hay purga, luego no hay visita — y la rama de sublayer de process_layer termina en
// su propio `return`, muy por delante de la llamada `tool_change(..., finish_layer=true)` que
// emite el relleno estructural. La entrada que el plan SÍ reservó para esa z se queda sin
// escribir y ahí queda aire. Medido: 84 planos con purga → 0 huecos; 6 sin purga → 5 huecos
// (BT), y los 6 huecos de familia A de BT-A salen todos de planos sin purga.
//
// EL ARREGLO: pedir el finish estructural explícitamente en esos planos. NO se toca el atajo
// de `_mp_toolchange` — ese atajo es CORRECTO (no hay que cambiar de herramienta); lo que
// falta es otra cosa, y meter ahí un toolchange que hoy no existe sería cirugía mayor en la
// zona más frágil del proyecto.
//
// 🚫 Esto NO es tapar un hueco con más flujo (§28): emite la pasada que el planificador ya
// había reservado, a su altura real, con su propio TCR. Mismo caudal, ni un mm³ de más.
//
// Guardas:
//  · `has_pending_structural()` es la única puerta — muda, y falsa cuando el slot ya se
//    emitió por otra vía (purga del plano, o el REDIRECT de un vecino: así es como
//    z=7.95857 no deja hueco en BT). Sin ella, doble emisión en los planos que sí purgaron.
//  · NO se toca `m_tool_change_idx` ni `m_last_wipe_tower_print_z`: el finish estructural
//    vive en su propio canal (indexado por z, no por cursor de slot) y esos dos gobiernan el
//    camino de capa real. Dejarlos quietos mantiene ese camino byte-idéntico.
// ---------------------------------------------------------------------------
std::string WipeTowerIntegration::emit_sublayer_plane_structural_finish(
    GCode& gcodegen, float plane_z, int tool)
{
    std::string gcode;
    if (gcodegen.m_neo_tower == nullptr)
        return gcode;                                  // Classic: inerte

    // NEOTKO_NEOTOWER_TAG s240b — interruptor de A/B: `NEOTKO_NO_SUBPLANE_FINISH=1` apaga
    // este fix sin recompilar.
    //
    // Existe porque en BT-A aparecieron 9 entradas fantasma en el canal de capa real y NO
    // hay forma de saber si son mías o si ya estaban: nunca se capturó el `finalize` de
    // BT-A antes del fix. Correlacioné proximidad (p=0.003) y me precipité — esa cuenta
    // tenía un confusor: tanto mis emisiones como los fantasmas se concentran en las zonas
    // con grupos MultiPass, y la tasa base la calculé sobre TODAS las entradas de plan,
    // incluidos tramos largos sin nada de MP. Dos exports del mismo binario, uno con la
    // variable y otro sin ella, lo zanjan sin discusión y sin otra compilación.
    static const bool _off = (std::getenv("NEOTKO_NO_SUBPLANE_FINISH") != nullptr);
    if (_off) {
        NEOTKO_LOG(WIPETOWER, "SUBPLANE_FINISH z=" << plane_z
            << " → APAGADO por NEOTKO_NO_SUBPLANE_FINISH (control A/B)");
        return gcode;
    }

    if (!gcodegen.m_neo_tower->has_pending_structural(plane_z)) {
        NEOTKO_LOG(WIPETOWER, "SUBPLANE_FINISH z=" << plane_z << " tool=T" << tool
            << " → NADA pendiente (sin finish planificado, ya emitido, o su banda de Z ya"
            << " tiene material) — sin tocar");
        return gcode;
    }

    // NEOTKO_NEOTOWER_TAG s240b — el writer DEBE estar ya en la herramienta del TCR.
    //
    // Este camino existe para planos que NO han cambiado de herramienta, así que por
    // construcción el writer está en la del plano, que es la del TCR estructural (identidad
    // T→T). Si no lo está, este plano SÍ ha tocado la torre y emitir aquí dejaría al writer
    // en un tool que el plan de la capa siguiente no espera — el fallo medido en BT-A
    // (9 entradas fantasma en el canal real). Con la guarda de cobertura de arriba no
    // debería ocurrir; si ocurre, quiero enterarme, no arreglarlo por lo bajo.
    const int _writer_tool = gcodegen.writer().extruder()
                             ? (int)gcodegen.writer().extruder()->id() : -1;

    auto struct_tcr = gcodegen.m_neo_tower->get_finish_layer(plane_z);
    if (!struct_tcr) {
        // has_pending_structural ya comprobó que existe y está en rango, así que un fallo
        // aquí significa que las dos consultas discrepan → decirlo alto, no seguir callando.
        BOOST_LOG_TRIVIAL(error)
            << "[NeoTower] SUBPLANE_FINISH: has_pending_structural(z=" << plane_z
            << ") dijo SÍ pero get_finish_layer falló — los dos índices divergen";
        return gcode;
    }

    if (_writer_tool >= 0 && (size_t)_writer_tool != struct_tcr->new_tool) {
        NEOTKO_LOG(WIPETOWER, "SUBPLANE_FINISH z=" << plane_z
            << " → ABORTA: writer en T" << _writer_tool
            << " pero el TCR estructural es T" << struct_tcr->new_tool
            << " — este plano YA tocó la torre; emitir aquí descuadraría la cadena"
            << " de herramientas de la capa real siguiente");
        return gcode;
    }

    NEOTKO_LOG(WIPETOWER, "SUBPLANE_FINISH z=" << plane_z << " tool=T" << tool
        << " → EMITE relleno estructural (plano sin purga que si no dejaría aire)"
        << " tcr_z=" << struct_tcr->print_z
        << " initial=T" << struct_tcr->initial_tool
        << " new=T" << struct_tcr->new_tool
        << " bytes=" << struct_tcr->gcode.size());

    // Se emite con la herramienta DEL TCR (== la del writer, comprobado arriba), no con la
    // que le pasen: así append_tcr no puede dejar el writer apuntando a otra cosa.
    const int _emit_tool = (int)struct_tcr->new_tool;
    gcode += gcodegen.is_BBL_Printer()
             ? PRIV_APPEND(append_tcr, *struct_tcr, _emit_tool, (double)plane_z)
             : PRIV_APPEND(append_tcr2_route, *struct_tcr, _emit_tool, (double)plane_z);
    return gcode;
}

// ---------------------------------------------------------------------------
// dispatch_neotower_sublayer_prime — sublayer-prime toolchange dispatch (BBL + non-BBL).
// Verbatim extraction of the NeoTower sublayer-prime block that used to live inline in the
// emit_local_z_unplanned_toolchange lambda of tool_change(). This is the FRAGILE, keyed
// sublayer channel where the 6 pinned baseline divergences live (§8.1): the get_tcr lookup
// (sublayer_ctx=true) and the s104-z plane-realign are UNTOUCHED — this is an EXTRACTION,
// not a flip. The original returned append_tcr(2)(...) directly from the lambda on a HIT;
// here that becomes an engaged optional the caller returns. MISS → std::nullopt so the
// caller falls through to the stock Local-Z path. The BBL/non-BBL ternary was always inline
// here (single block, not a split mirror) so it stays as-is.
// ---------------------------------------------------------------------------
std::optional<std::string> WipeTowerIntegration::dispatch_neotower_sublayer_prime(
    GCode& gcodegen, int extruder_id, double toolchange_print_z, double tower_z,
    bool local_z_sublayer_ctx)
{
    if (gcodegen.m_neo_tower != nullptr && gcodegen.writer().extruder() != nullptr) {
        const size_t current_tool = gcodegen.writer().extruder()->id();
        auto tcr_opt = gcodegen.m_neo_tower->get_tcr(
            float(toolchange_print_z), current_tool, size_t(extruder_id),
            /*sublayer_ctx=*/local_z_sublayer_ctx);
        if (tcr_opt) {
            // s104-z plane-realign: emit a fused/redirected TCR at ITS plane, not the
            // requesting sublayer's z (printing it at the requester's z drops the purge
            // band one plane down onto already-purged strip → double material + hole).
            // Only upward; plain HITs have delta ~0 (verified Paso 0) and are untouched.
            double emit_z = tower_z;
            if ((double)tcr_opt->print_z > toolchange_print_z + (double)NeoTowerZ::Z_EPS_PLAN) {
                emit_z = tower_z + ((double)tcr_opt->print_z - toolchange_print_z);
                NEOTKO_LOG(WIPETOWER, "Z_REALIGN(sub-prime): req_z=" << toolchange_print_z
                    << " tcr.print_z=" << tcr_opt->print_z << " emit_z=" << emit_z);
            }
            NEOTKO_LOG(WIPETOWER, "SUB_PRIME_EMIT z=" << toolchange_print_z
                << " old=" << current_tool << " new=" << extruder_id
                << " emit_z=" << emit_z);
            return gcodegen.is_BBL_Printer()
                       ? PRIV_APPEND(append_tcr, *tcr_opt, extruder_id, emit_z)
                       : PRIV_APPEND(append_tcr2_route, *tcr_opt, extruder_id, emit_z);
        }
        NEOTKO_LOG(WIPETOWER, "SUB_PRIME_MISS z=" << toolchange_print_z
            << " old=" << current_tool << " new=" << extruder_id
            << " — falling back to stock Local-Z path");
    }
    return std::nullopt;
}

// ---------------------------------------------------------------------------
// dispatch_local_z_planned — NEOTKO_LOCALZ_TAG s355.
// The stock "Local-Z toolchange emitted from preplanned wipe tower sequence" block of
// emit_local_z_unplanned_toolchange (GCode.cpp), moved here verbatim with two changes: it runs
// BEFORE the NeoTower keyed sublayer dispatch (a Local-Z request could otherwise take a nominal
// TCR that shares its (z, old, new) key — seen in the s355 log: the layer's own 0>1 was eaten by
// the first Local-Z 0>1), and it emits through PRIV_APPEND like every other toolchange.
// Classic: identical output (PRIV_APPEND is the identity without a NeoTower, and the keyed
// dispatch it now precedes returns nullopt there).
// ---------------------------------------------------------------------------
std::optional<std::string> WipeTowerIntegration::dispatch_local_z_planned(
    GCode& gcodegen, int extruder_id, double tower_z)
{
    if (m_layer_idx < 0 || size_t(m_layer_idx) >= m_local_z_tool_changes.size() ||
        size_t(m_layer_idx) >= m_local_z_tool_change_idx.size())
        return std::nullopt;
    size_t &local_z_tool_change_idx = m_local_z_tool_change_idx[size_t(m_layer_idx)];
    const auto &layer_local_z_tool_changes = m_local_z_tool_changes[size_t(m_layer_idx)];
    if (local_z_tool_change_idx >= layer_local_z_tool_changes.size())
        return std::nullopt;

    const WipeTower::ToolChangeResult &local_z_tcr = layer_local_z_tool_changes[local_z_tool_change_idx];
    const int current_tool = gcodegen.writer().extruder() != nullptr ? int(gcodegen.writer().extruder()->id()) : -1;
    if (local_z_tcr.new_tool == extruder_id &&
        (current_tool < 0 || local_z_tcr.initial_tool == current_tool)) {
        ++local_z_tool_change_idx;
        BOOST_LOG_TRIVIAL(debug) << "Local-Z toolchange emitted from preplanned wipe tower sequence"
                                 << " layer_idx=" << m_layer_idx
                                 << " extruder_id=" << extruder_id
                                 << " local_z_tool_change_idx=" << (local_z_tool_change_idx - 1);
        NEOTKO_LOG(WIPETOWER, "LOCALZ_PLANNED_EMIT layer_idx=" << m_layer_idx
            << " idx=" << (local_z_tool_change_idx - 1) << "/" << layer_local_z_tool_changes.size()
            << " T" << current_tool << ">T" << extruder_id << " tcr_z=" << local_z_tcr.print_z);
        return gcodegen.is_BBL_Printer() ? PRIV_APPEND(append_tcr, local_z_tcr, extruder_id, tower_z) :
                                           PRIV_APPEND(append_tcr2_route, local_z_tcr, extruder_id, tower_z);
    }

    BOOST_LOG_TRIVIAL(warning) << "Local-Z preplanned wipe tower sequence mismatch, falling back"
                               << " layer_idx=" << m_layer_idx
                               << " requested_extruder=" << extruder_id
                               << " current_tool=" << current_tool
                               << " planned_initial=" << local_z_tcr.initial_tool
                               << " planned_new=" << local_z_tcr.new_tool
                               << " local_z_tool_change_idx=" << local_z_tool_change_idx;
    NEOTKO_LOG(WIPETOWER, "LOCALZ_PLANNED_MISMATCH layer_idx=" << m_layer_idx
        << " idx=" << local_z_tool_change_idx << "/" << layer_local_z_tool_changes.size()
        << " asked=T" << current_tool << ">T" << extruder_id
        << " planned=T" << local_z_tcr.initial_tool << ">T" << local_z_tcr.new_tool);
    return std::nullopt;
}

// ---------------------------------------------------------------------------
// emit_orphan_finish_layers_until_z — s79j Bug 04 residual: emit orphan plan slots
// between the previously visited z (m_orphan_floor_z) and `next_visited_z`. Layers in
// the support air-gap exist in NeoTower's m_tool_changes plan but are absent from
// layers_to_print, so the normal sync_to_z + process_layer pipeline never dispatches
// their TCRs and the wipe tower develops a structural hole. NeoTower-gated → inert for
// Classic (returns immediately when m_neo_tower == nullptr). Companion of sync_to_z
// (GCode.hpp). Declaration lives in GCode.hpp:150; definition MOVED VERBATIM here
// (s205-5b.3b TU-move) from GCode.cpp — behaviour identical, only the TU changed.
// ---------------------------------------------------------------------------
std::string WipeTowerIntegration::emit_orphan_finish_layers_until_z(GCode& gcodegen, float next_visited_z)
{
    std::string gcode;
    if (gcodegen.m_neo_tower == nullptr) {
        m_orphan_floor_z = next_visited_z;
        return gcode;
    }
    const float EPS = NeoTowerZ::Z_EPS_PLAN;
    // First call: no previous floor → bootstrap and emit nothing (avoids spuriously
    // emitting priming-like entries below the first visited layer).
    if (m_orphan_floor_z == std::numeric_limits<float>::lowest()) {
        m_orphan_floor_z = next_visited_z;
        return gcode;
    }
    const float lo = m_orphan_floor_z;
    const float hi = next_visited_z - EPS;
    int highest_emitted_idx = -1;
    // NEOTKO_NEOTOWER_TAG s240 — traza INCONDICIONAL de la ventana y de los descartes.
    //
    // Hasta ahora esta función sólo escribía cuando emitía algo. En BIGTEST eso son CERO
    // líneas en todo el slice, y con cero líneas no se puede distinguir "no me han llamado"
    // de "me han llamado y he descartado todo" — que son bugs en ficheros distintos. Es la
    // reincidencia exacta de la lección de s238: un log que sólo escribe cuando actúa no
    // sirve para DESCARTAR. Ahora habla siempre, y dice por qué descarta cada slot.
    //
    // Dato clave que esta traza hace visible: la ventana es ABIERTA por abajo
    // (`pz <= lo + EPS` descarta), así que un slot que caiga EXACTAMENTE sobre una z ya
    // visitada no lo recoge nadie — ni este drenador ni el bucle de extrusores de
    // process_layer si esa capa no tiene extrusores. Ese es el agujero por el que se
    // escapan los finish estructurales de plano de sublayer (§28, familia A).
    int n_below = 0, n_above = 0, n_empty = 0, n_emit = 0;
    for (int i = 0; i < (int)m_tool_changes.size(); ++i) {
        if (m_tool_changes[i].empty()) { ++n_empty; continue; }
        const float pz = (float)m_tool_changes[i].front().print_z;
        if (pz <= lo + EPS) { ++n_below; continue; }   // already past the floor
        if (pz >= hi)       { ++n_above; continue; }   // current or future visited
        const WipeTower::ToolChangeResult& tcr = m_tool_changes[i].front();
        NeoDebug::write(NeoDebug::WIPETOWER,
            std::string("ORPHAN_EMIT z=") + std::to_string(pz)
            + " floor=" + std::to_string(lo)
            + " until_z=" + std::to_string(next_visited_z)
            + " layer_idx=" + std::to_string(i)
            + " T" + std::to_string(tcr.initial_tool)
            + "->T" + std::to_string(tcr.new_tool));
        gcode += PRIV_APPEND(append_tcr2_route, tcr, tcr.new_tool, pz);
        // NEOTKO_NEOTOWER_TAG s205-5b.2b — shadow the orphan-finish emission (front slot,
        // si=0). Identity front = structural finish channel; otherwise the tcr channel.
        gcodegen.m_neo_tower->record_shadow_slot(false,
            /*from_finish=*/(tcr.initial_tool == tcr.new_tool), (size_t)i, 0);
        highest_emitted_idx = i;
        ++n_emit;   // NEOTKO_NEOTOWER_TAG s240
    }
    // NEOTKO_NEOTOWER_TAG s240 — el resumen de la ventana, se haya emitido o no.
    NeoDebug::write(NeoDebug::WIPETOWER,
        std::string("ORPHAN_WINDOW until_z=") + std::to_string(next_visited_z)
        + " ventana=(" + std::to_string(lo) + ".." + std::to_string(hi) + ")"
        + " emitidos=" + std::to_string(n_emit)
        + " descartados_por_debajo=" + std::to_string(n_below)
        + " descartados_por_arriba=" + std::to_string(n_above)
        + " slots_vacios=" + std::to_string(n_empty));

    if (highest_emitted_idx >= 0) {
        m_layer_idx = highest_emitted_idx;
        m_tool_change_idx = 0;
        if (size_t(m_layer_idx) < m_local_z_tool_change_idx.size())
            m_local_z_tool_change_idx[size_t(m_layer_idx)] = 0;
        if (size_t(m_layer_idx) < m_local_z_reserve_slot_idx.size())
            m_local_z_reserve_slot_idx[size_t(m_layer_idx)] = 0;
    }
    m_orphan_floor_z = next_visited_z;
    return gcode;
}

// ---------------------------------------------------------------------------
// NEOTKO_NEOTOWER_TAG — append_tcr2_neo (18-nov-2026, independencia de torres).
// Copia LITERAL de WipeTowerIntegration::append_tcr2 (GCode.cpp, base Snapmaker 2.4.0) con
// todos los ganchos de NeoTower (Z-restore s44, libro de Z s159, aparcado en seco
// s357, boquilla arriba s356). NeoTower emite SOLO por aquí (append_tcr2_route);
// la append_tcr2 de GCode.cpp queda para la Classic y puede cambiarse entera por la de
// Snapmaker al portar (2.4.1+). G-code idéntico al de antes de la separación.
// Plan: docs/WIP/TORRE_INDEPENDENCIA_PREPLAN.md
// ---------------------------------------------------------------------------
static inline Point neo_wt_point_to_object_point(GCode& gcodegen, const Vec2f& wipe_tower_pt)
{
    return Point(scale_(wipe_tower_pt.x() - gcodegen.origin()(0)), scale_(wipe_tower_pt.y() - gcodegen.origin()(1)));
}

static inline void neo_check_add_eol(std::string& gcode)
{
    if (!gcode.empty() && gcode.back() != '\n')
        gcode += '\n';
}

std::string WipeTowerIntegration::append_tcr2_route(GCode& gcodegen, const WipeTower::ToolChangeResult& tcr, int new_extruder_id, double z) const
{
    return gcodegen.m_neo_tower != nullptr ? append_tcr2_neo(gcodegen, tcr, new_extruder_id, z)
                                           : append_tcr2(gcodegen, tcr, new_extruder_id, z);
}

std::string WipeTowerIntegration::append_tcr2_neo(GCode& gcodegen, const WipeTower::ToolChangeResult& tcr, int new_extruder_id, double z) const
{
    if (new_extruder_id != -1 && new_extruder_id != tcr.new_tool) {
        // NEOTKO s136-dbg — plan↔emisión desync forensic dump (behavior-neutral). Logs the full
        // planned TC sequence for this layer before throwing, so the painter(T2)+ColorStitch
        // sublayer entry-tool divergence is captured in /tmp/neotko_wipetower.log.
        if (NeoDebug::enabled(NeoDebug::WIPETOWER)
            && m_layer_idx >= 0 && m_layer_idx < (int)m_tool_changes.size()) {
            std::ostringstream _d;
            _d << "APPEND_TCR2_DESYNC layer_idx=" << m_layer_idx
               << " tc_idx=" << m_tool_change_idx
               << " req=T" << new_extruder_id
               << " got=T" << tcr.initial_tool << "->T" << tcr.new_tool
               << " plan=[";
            for (const auto& _t : m_tool_changes[m_layer_idx])
                _d << "T" << _t.initial_tool << "->T" << _t.new_tool << "@z" << _t.print_z << ",";
            _d << "]";
            NeoDebug::write(NeoDebug::WIPETOWER, _d.str());
        }
        throw Slic3r::InvalidArgument(Slic3r::format(
            "Error: WipeTowerIntegration::append_tcr unexpected toolchange: layer_idx=%1% tool_change_idx=%2% requested=%3% expected=%4% initial=%5%",
            m_layer_idx, m_tool_change_idx, new_extruder_id, tcr.new_tool, tcr.initial_tool));
    }

    std::string gcode;

    // Toolchangeresult.gcode assumes the wipe tower corner is at the origin (except for priming lines)
    // We want to rotate and shift all extrusions (gcode postprocessing) and starting and ending position
    float alpha = m_wipe_tower_rotation / 180.f * float(M_PI);

    auto transform_wt_pt = [&alpha, this](const Vec2f& pt) -> Vec2f {
        Vec2f out = Eigen::Rotation2Df(alpha) * pt;
        out += m_wipe_tower_pos;
        return out;
    };

    Vec2f start_pos = tcr.start_pos;
    Vec2f end_pos   = tcr.end_pos;
    if (!tcr.priming) {
        start_pos = transform_wt_pt(start_pos);
        end_pos   = transform_wt_pt(end_pos);
    }

    Vec2f wipe_tower_offset   = tcr.priming ? Vec2f::Zero() : m_wipe_tower_pos;
    float wipe_tower_rotation = tcr.priming ? 0.f : alpha;
    Vec2f plate_origin_2d(m_plate_origin(0), m_plate_origin(1));

    // For Snapmaker Artision
    gcodegen.m_next_wipe_x = 0;
    gcodegen.m_next_wipe_y = 0;
    auto transformed_pos   = Eigen::Rotation2Df(wipe_tower_rotation) * tcr.start_pos + wipe_tower_offset;
    gcodegen.m_next_wipe_x = transformed_pos(0);
    gcodegen.m_next_wipe_y = transformed_pos(1);

    std::string tcr_rotated_gcode = post_process_wipe_tower_moves(tcr, wipe_tower_offset, wipe_tower_rotation);

    gcode += gcodegen.writer().unlift(); // Make sure there is no z-hop (in most cases, there isn't).

    double current_z = gcodegen.writer().get_position().z();

    if (z == -1.) // in case no specific z was provided, print at current_z pos
        z = current_z;

    // NEOTKO_NEOTOWER_TAG s159-dbg — per-TCR Z ledger entry snapshot (behaviour-neutral).
    // Captured before any travel/toolchange/macro mutates Z; emitted at the end of the fn.
    const double _zl_emit_z   = z;
    const double _zl_cur_z    = current_z;
    bool         _zl_restored = false;

    const bool needs_toolchange = gcodegen.writer().need_toolchange(new_extruder_id);
    const bool will_go_down     = !is_approx(z, current_z);
    const bool is_ramming       = (gcodegen.config().single_extruder_multi_material) ||
                            (!gcodegen.config().single_extruder_multi_material &&
                             get_value_at(gcodegen.config(), gcodegen.config().filament_multitool_ramming, ConfigFlowDomain::Filament, tcr.initial_tool));
    // Optional private tower type: the outgoing tool may arrive at the tower retracted and wipe
    // towards tcr.priv_park during the toolchange retraction.
    const bool priv_dry_park = gcodegen.m_neo_tower != nullptr &&
        NeoTower::private_dry_arrival(gcodegen.config(), gcodegen.writer(), tcr, new_extruder_id, needs_toolchange);
    bool priv_arrived = false;   // the nozzle stands on start_pos (the wipe starts from last_pos)
    const bool should_travel_to_tower = !tcr.priming && (tcr.force_travel     // wipe tower says so
                                                         || !needs_toolchange // this is just finishing the tower with no toolchange
                                                         || is_ramming);

    if (should_travel_to_tower || gcodegen.m_need_change_layer_lift_z) {
        // FIXME: It would be better if the wipe tower set the force_travel flag for all toolchanges,
        // then we could simplify the condition and make it more readable.
        auto type = ZHopType(get_value_at(gcodegen.m_config, gcodegen.m_config.z_hop_types, ConfigFlowDomain::Filament, gcodegen.m_writer.extruder()->id()));
        if (type == ZHopType::zhtAuto) {
            type = ZHopType::zhtSpiral;
        }
        auto lift_type = gcodegen.to_lift_type(type);

        if (gcodegen.m_config.z_hop_when_prime.get_at(gcodegen.m_writer.extruder()->id())) {
            gcode += gcodegen.retract(false, false, lift_type);
        }

        gcodegen.m_avoid_crossing_perimeters.use_external_mp_once();
        gcode += gcodegen.travel_to(neo_wt_point_to_object_point(gcodegen, start_pos + plate_origin_2d), erMixed,
                                    "Travel to a Wipe Tower");
        if (priv_dry_park) {
            gcode += gcodegen.writer().unlift();   // stays retracted
            priv_arrived = true;
        } else
            gcode += gcodegen.unretract();
    } else {
        // When this is multiextruder printer without any ramming, we can just change
        // the tool without travelling to the tower.
    }

    if (will_go_down && priv_dry_park) {
        gcode += gcodegen.writer().travel_to_z(z, "Travel down to the last wipe tower layer.");
    } else if (will_go_down) {
        gcode += gcodegen.writer().retract();
        gcode += gcodegen.writer().travel_to_z(z, "Travel down to the last wipe tower layer.");
        gcode += gcodegen.writer().unretract();
    }

    std::string toolchange_gcode_str;
    std::string deretraction_str;
    if (tcr.priming || (new_extruder_id >= 0 && needs_toolchange)) {
        if (priv_dry_park && priv_arrived && tcr.priv_has_park) {
            gcodegen.m_wipe.path = Polyline{ neo_wt_point_to_object_point(gcodegen, start_pos + plate_origin_2d),
                                             neo_wt_point_to_object_point(gcodegen, transform_wt_pt(tcr.priv_park) + plate_origin_2d) };
        } else
        if (is_ramming)
            gcodegen.m_wipe.reset_path();                                           // We don't want wiping on the ramming lines.
        toolchange_gcode_str = gcodegen.set_extruder(new_extruder_id, tcr.print_z); // TODO: toolchange_z vs print_z
        // NEOTKO_NEOTOWER_TAG — s44 Z-restore must also fire under NeoTower (enable_prime_tower
        // is OFF when NeoTower owns the tower). Without this, the machine change_filament_gcode
        // macro (position[2]+=2.0 + G1 Z1.5) leaves Z shifted/lifted and the sublayer extrusions
        // float. Matches fork GCode.cpp:1107. Additive gate → Classic path byte-identical.
        if (gcodegen.config().enable_prime_tower || gcodegen.m_neo_tower != nullptr) {
            deretraction_str += gcodegen.writer().travel_to_z(z, "Force restore layer Z", true);
            Vec3d position{gcodegen.writer().get_position()};
            position.z() = z;
            gcodegen.writer().set_position(position);
            deretraction_str += gcodegen.unretract();
            _zl_restored = true;   // NEOTKO_NEOTOWER_TAG s159-dbg — s44 Z-restore fired
        }
    }

    // Insert the toolchange and deretraction gcode into the generated gcode.

    DynamicConfig config;
    config.set_key_value("change_filament_gcode", new ConfigOptionString(toolchange_gcode_str));
    config.set_key_value("deretraction_from_wipe_tower_generator", new ConfigOptionString(deretraction_str));
    config.set_key_value("layer_num", new ConfigOptionInt(gcodegen.m_layer_index));
    config.set_key_value("layer_z", new ConfigOptionFloat(tcr.print_z));
    config.set_key_value("toolchange_z", new ConfigOptionFloat(z));

    std::string tcr_gcode,
        tcr_escaped_gcode = gcodegen.placeholder_parser_process("tcr_rotated_gcode", tcr_rotated_gcode, new_extruder_id, &config);
    unescape_string_cstyle(tcr_escaped_gcode, tcr_gcode);
    gcode += tcr_gcode;
    neo_check_add_eol(toolchange_gcode_str);

    // SoftFever: set new PA for new filament
    if (new_extruder_id != -1 && get_value_at(gcodegen.config(), gcodegen.config().enable_pressure_advance, ConfigFlowDomain::Filament, new_extruder_id)) {
        gcode += gcodegen.writer().set_pressure_advance(get_value_at(gcodegen.config(), gcodegen.config().pressure_advance, ConfigFlowDomain::Filament, new_extruder_id));
        // Orca: Adaptive PA
        // Reset Adaptive PA processor last PA value
        gcodegen.m_pa_processor->resetPreviousPA(get_value_at(gcodegen.config(), gcodegen.config().pressure_advance, ConfigFlowDomain::Filament, new_extruder_id));
    }

    // A phony move to the end position at the wipe tower.
    gcodegen.writer().travel_to_xy((end_pos + plate_origin_2d).cast<double>());
    gcodegen.set_last_pos(neo_wt_point_to_object_point(gcodegen, end_pos + plate_origin_2d));
    // Optional private tower type: it may leave the nozzle at the toolchange Z; the next
    // extrusion lowers it at its own start point (GCode::_extrude brings Z back to m_nominal_z
    // after the travel).
    const bool priv_stay_up = gcodegen.m_neo_tower != nullptr &&
        NeoTower::private_keeps_nozzle_up(gcodegen.config(), gcodegen.writer(), tcr.gcode, z, current_z);
    if (priv_stay_up) {
    } else if (!is_approx(z, current_z)) {
        gcode += gcodegen.writer().retract();
        gcode += gcodegen.writer().travel_to_z(current_z, "Travel back up to the topmost object layer.");
        gcode += gcodegen.writer().unretract();
    }

    else {
        // Prepare a future wipe.
        gcodegen.m_wipe.reset_path();
        for (const Vec2f& wipe_pt : tcr.wipe_path)
            gcodegen.m_wipe.path.points.emplace_back(neo_wt_point_to_object_point(gcodegen, transform_wt_pt(wipe_pt)));
    }

    // Let the planner know we are traveling between objects.
    gcodegen.m_avoid_crossing_perimeters.use_external_mp_once();
    // NEOTKO_SANDWICH_TAG s119 (port s127) — width/role tag desync fix. The prime-tower
    // TCR is spliced as raw gcode (its own ;WIDTH:0.5 / ;TYPE:Prime tower text) and does
    // NOT update m_last_processor_extrusion_role. When the object resumes at the SAME path
    // width as before the tower (sandwich ColorStitch buckets share width across passes),
    // _extrude sees role unchanged + width unchanged → SKIPS re-emitting ;WIDTH/;HEIGHT →
    // the viewer renders the resumed path at the tower's 0.5 width (looks massively
    // over-extruded; flow E is actually identical). Mark the role erWipeTower so
    // last_was_wipe_tower forces the resuming path to re-declare its tags. Verified s127:
    // object cap E identical fork↔SNAP, only the WIDTH/HEIGHT tags were missing in SNAP.
    if (!gcode.empty())
        gcodegen.m_last_processor_extrusion_role = erWipeTower;

    // NEOTKO_NEOTOWER_TAG s159-dbg — per-TCR Z ledger. One line per DISPATCHED TCR, in
    // physical emission order, into /tmp/neotko_wipetower.log (gated ORCA_DEBUG_WIPETOWER).
    // Exposes the full Z round-trip so the macro-induced desync (change_filament_gcode does
    // position[2]+=2.0 + G91 G1 Z1.5) and any negative emit-Z / carried-in Z (physical -Z
    // crash) are visible without dumping the multi-MB object gcode. `emit_z` is the value the
    // s44 restore forces the nozzle to (851-854); `writer_z_in` is what a previous TCR left
    // behind (chain of custody — watch it drift TCR→TCR); `writer_z_out` should return to
    // writer_z_in (round-trip via the travel-back at ~887). Join to
    // /tmp/neotko_wipetower_tcrs.txt by (print_z, T_init->T_new). Behaviour-neutral.
    if (NeoDebug::enabled(NeoDebug::WIPETOWER)) {
        const double _zl_out  = gcodegen.writer().get_position().z();
        const double _zl_zoff = gcodegen.config().z_offset.value;
        std::ostringstream _zl;
        _zl << "ZTRACE T" << tcr.initial_tool << "->T" << tcr.new_tool
            << " print_z=" << tcr.print_z
            << " emit_z=" << _zl_emit_z
            << " z_offset=" << _zl_zoff
            << " writer_z_in=" << _zl_cur_z
            << " will_go_down=" << (int)(! is_approx(_zl_emit_z, _zl_cur_z))
            << " restore_fired=" << (int)_zl_restored
            << " writer_z_out=" << _zl_out;
        if (_zl_emit_z < 0.0 || _zl_cur_z < 0.0 || _zl_out < 0.0)
            _zl << "  [NEG_Z_CRASH]";
        if (! _zl_restored && new_extruder_id >= 0 && needs_toolchange)
            _zl << "  [RESTORE_SKIPPED]";
        NeoDebug::write(NeoDebug::WIPETOWER, _zl.str());
    }
    return gcode;
}


} // namespace Slic3r
