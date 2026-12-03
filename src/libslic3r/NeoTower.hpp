// NeoTower.hpp — Post-slice wipe tower for Neotko FullSpectrum 0.95
//
// PROBLEM WITH WipeTower2:
//   plan_toolchange() is called layer-by-layer DURING slicing → no global view.
//   MultiPass sublayers require a bolt-on hack (NEOTKO_MULTIPASS_PRIME_TAG +
//   plan_local_z_reserve) because WipeTower2 cannot see sublayer events at all.
//
// NEOTOWER SOLUTION:
//   1. collect_all_events() — runs AFTER ToolOrdering + m_multipass_sublayers are
//      fully built. Sees every toolchange in the print, real layers AND sublayers.
//   2. plan() — groups events by z_nominal, assigns sub-slots for sublayer events.
//      Tower geometry (width/depth) computed globally from max wipe volume.
//   3. generate() — iterates the plan, calls WipeTower2::local_z_tool_change() for
//      each slot. Output is std::vector<std::vector<WipeTower::ToolChangeResult>>,
//      identical in type to WipeTower2::generate() output.
//
// REUSE STRATEGY:
//   WipeTower2::local_z_tool_change(new_tool, cleaning_box, wipe_volume) is a
//   PUBLIC method that accepts an external cleaning_box. NeoTower builds the
//   correct cleaning_box per slot and delegates all GCode generation to it.
//   No duplication of WipeTowerWriter2 or toolchange_Unload/Change/Load/Wipe.
//   No friend declarations needed.
//
// INTEGRATION:
//   - NeoTower is activated when Print config key `neotko_wipe_tower` == true.
//   - Print.cpp::_make_wipe_tower() calls NeoTower::collect_and_plan() instead
//     of the WipeTower2 plan_toolchange loop.
//   - The NEOTKO_MULTIPASS_PRIME_TAG block in Print.cpp is a no-op when active.
//   - GCode.cpp calls neotower.get_tcr(z, old_tool, new_tool) instead of
//     wipe_tower.tool_change(new_tool).
//
// NEOTKO_NEOTOWER_TAG_START

#pragma once

#include <vector>
#include <map>
#include <unordered_map>
#include <optional>
#include <cstddef>
#include <cstdint>

#include "libslic3r/libslic3r.h"           // coordf_t
#include "libslic3r/Point.hpp"              // Points, Vec3d (first_layer_corners)
#include "libslic3r/GCode/WipeTower.hpp"   // WipeTower::ToolChangeResult, box_coordinates
#include <memory>
#include "libslic3r/GCode/NeoWipeTower.hpp"  // NEOTKO_NEOWIPETOWER_TAG s205-5a.1 — own copy of WipeTower2, isolates NeoTower from upstream WipeTower2

namespace Slic3r {

class Print;
class PrintConfig;
class GCodeWriter;
class PrintRegionConfig;

// ---------------------------------------------------------------------------
// NeoTowerEvent
//
// One toolchange anywhere in the print. Collected from:
//   - LayerTools (real layers, has_wipe_tower == true)  → is_sublayer = false
//   - PrintObject::m_multipass_sublayers                → is_sublayer = true
//
// All events are collected AFTER ToolOrdering is complete.
// ---------------------------------------------------------------------------
struct NeoTowerEvent {
    // Nominal layer Z (the real LayerTools::print_z this event belongs to).
    // For sublayer events this is the parent real layer's Z, not the sub-Z.
    float  z_nominal    = 0.f;

    // Actual Z at which the toolchange physically executes.
    //   Real layer:    z_actual == z_nominal
    //   Sublayer:      z_actual  < z_nominal  (the MultiPass virtual sub-Z)
    float  z_actual     = 0.f;

    // Nominal layer height of the REAL layer (not the sublayer slice height).
    // Used for slot height calculation.
    float  layer_height = 0.f;

    // 0-based physical extruder IDs.
    size_t old_tool     = 0;
    size_t new_tool     = 0;

    // Volume of filament to purge (mm³).
    // Real-layer events: from wipe_volumes matrix * flush_multiplier.
    // Sublayer/prime events: from multipass_prime_volume config.
    float  wipe_volume  = 0.f;

    // True for MultiPass virtual sublayer events.
    bool   is_sublayer  = false;

    // NEOTKO_NEOTOWER_TAG s114 — standalone painted-layer plane. True for a
    // sublayer event whose z_nominal carries NO real (non-sublayer) event: the
    // canonical layer is realised ENTIRELY by MultiPass sublayers (PathBlend /
    // ColorStitch / mixed / any gradient shape) → it IS the layer, not a decoration
    // of a real one. The s102-h lámina test (z_nominal-z_actual < SAME_PLANE_MAX_OFF)
    // assumes a real parent builds the frame; for a fully-painted layer there is
    // none, so it must be treated as a structural plane (keep wall+grid, advance
    // the emitting-plane tracker). Marked once in generate() by composition, so
    // the signal is effect/shape-agnostic. Set false on real layers and on
    // sublayers that genuinely decorate a real layer at the same z_nominal.
    bool   standalone_plane = false;

    // NEOTKO_MPSCHEDULER_TAG s79b — sandwich-context TC: the tower visit must still happen
    // (drip control), but the ramming EXTRUSION is skipped so the deposit lands in the
    // before-print wipe instead of the after-print ramming. Set for sublayer band TCs and
    // the post-sandwich perimeter recovery TC. Body real-layer TCs leave this false (they
    // keep full ramming — their box is large enough that ramming doesn't starve the wipe).
    bool   no_ramming   = false;

    // NEOTKO_NEOTOWER_TAG s205-5b.2c — synthetic cross-product spare. The MP sublayer
    // scheduler seeds every (old,new) pair a plane MIGHT need (obj==nullptr synthetics,
    // CANON_SYNTH loop) because the same-colour grouping / tetris stacking order is
    // decided at EMISSION time, not plan time. Such a spare consumed 0× at runtime is
    // expected (the grouping chose another entry chain) → shadow census, not a phantom
    // violation. Real chain events and real painted sublayers leave this false.
    bool   speculative  = false;
};

// ---------------------------------------------------------------------------
// LayerKind / TowerEvent — NEOTKO_NEOTOWER_TAG s205-5b.1 (single-source, step 1)
//
// TowerEvent is the CANONICAL, emission-ordered record of one TCR that GCode
// consumes. It is a faithful shadow of the five lookup maps, built in generate()
// in the exact order the maps are populated. Step 5b.1 only PRODUCES this list
// (data-only) + validates it (V18 bijection); GCode still consumes via get_tcr().
// Later 5b sub-phases make GCode consume this list positionally and demolish the
// mirror. LayerKind tags which emittable channel each entry belongs to; it is a
// classification of the TCR, NOT (yet) a replacement of NeoTowerEvent's bools.
// ---------------------------------------------------------------------------
enum class LayerKind : uint8_t {
    Real,          // real-layer toolchange   → m_tcr_index
    Sublayer,      // MultiPass sublayer TC    → m_tcr_index_sub
    Structural,    // T→T finish_layer         → m_finish_layer_index (si always 0)
    Bridge,        // bridge TC (chain gap)    → m_tcr_index
    BridgeMerged,  // fused bridge+real TCR     → m_merged_index (li = idx into m_merged_tcrs)
};

struct TowerEvent {
    float     z_actual = 0.f;
    size_t    old_tool = 0;
    size_t    new_tool = 0;
    LayerKind kind     = LayerKind::Real;
    // The map key this entry was registered under: make_key(z,old,new) for
    // Real/Sublayer/Bridge/BridgeMerged, z_um(z) for Structural.
    uint64_t  key      = 0;
    // Target: {li, si} into m_result for Real/Sublayer/Structural/Bridge.
    // For BridgeMerged, li = index into m_merged_tcrs, si unused (0).
    size_t    li       = 0;
    size_t    si       = 0;
    // NEOTKO_NEOTOWER_TAG s205-5b.2c — speculative spare: the plan registered this
    // slot but runtime grouping may legitimately not consume it (0× → census, not a
    // phantom violation). Set for: synthetic sublayer TCs (NeoTowerEvent::speculative),
    // sublayer-plane structural finishes (is_sublayer identity), and BridgeMerged
    // (folded away when the bridge isn't needed). Real TCs / real frame-growth = false.
    bool      speculative = false;
};

// NEOTKO_NEOTOWER_TAG s205-5b.2 — one runtime emission: the actual TCR slot that
// get_tcr()/get_finish_layer() resolved and GCode emitted. `merged` picks the
// storage: m_merged_tcrs[a] (merged==true) vs m_result[a][b]. The ordered vector
// of these captures the EMPIRICAL emission order for free (input to 5b.3's queue).
struct ShadowSlot {
    bool   merged      = false;  // m_merged_tcrs[a] vs m_result[a][b]
    // from_finish disambiguates the two channels that can point at the SAME
    // m_result[a][b] slot: get_finish_layer() (Structural, true) vs get_tcr()
    // (Real/Sublayer/Bridge, false). Without it a Structural{li,0} and a Real{li,0}
    // would alias in the reverse map → false double-emit + false phantom.
    bool   from_finish = false;
    size_t a           = 0;
    size_t b           = 0;
};

// ---------------------------------------------------------------------------
// NeoTowerSlot
//
// One physical wipe action at a specific Z within a NeoTowerLayer.
// Multiple slots can be stacked within one nominal layer to handle sublayer
// events at different sub-heights.
// ---------------------------------------------------------------------------
struct NeoTowerSlot {
    // Absolute Z of the nozzle when it enters the tower for this action.
    float  z           = 0.f;

    // Height budget for this wipe action (mm).
    //   Nominal slot:   == NeoTowerLayer::layer_height
    //   Sublayer slot:  min_layer_height (>= 0.04 mm, <= layer_height/2)
    float  slot_height = 0.f;

    // 0-based physical extruder IDs.
    size_t old_tool    = 0;
    size_t new_tool    = 0;

    // Volume to purge (mm³).
    float  wipe_volume = 0.f;

    // Index into merged all_events (plan-local) for traceability.
    size_t event_idx   = 0;
};

// ---------------------------------------------------------------------------
// NeoTowerLayer
//
// All wipe actions for one nominal layer, sorted by slot Z ascending.
// The highest-Z slot corresponds to the nominal layer's toolchange (if any);
// lower slots are sublayer events.
// ---------------------------------------------------------------------------
struct NeoTowerLayer {
    // Matches the real LayerTools::print_z.
    float z_nominal    = 0.f;

    // Real layer height.
    float layer_height = 0.f;

    // Slots in ascending Z order. May be empty if only structural pass needed.
    std::vector<NeoTowerSlot> slots;

    // True if this layer needs a structural perimeter even without toolchanges
    // (maintains tower integrity). If false and slots is empty, layer is skipped.
    bool  needs_structure = false;
};

// ---------------------------------------------------------------------------
// NeoTowerPlan
//
// The complete planned tower for the whole print.
// Built by NeoTower::plan(), consumed by NeoTower::generate().
// ---------------------------------------------------------------------------
struct NeoTowerPlan {
    // Tower position: bottom-left corner in print-space mm.
    float tower_x     = 0.f;
    float tower_y     = 0.f;

    // Rectangular footprint: fixed width, decoupled calculated depth.
    // Computed from max wipe volume + perimeter allowance.
    float tower_width = 0.f;
    float tower_depth = 0.f;  // decoupled rectangular depth

    // All layers, ascending Z.
    std::vector<NeoTowerLayer> layers;
};

// ---------------------------------------------------------------------------
// NeoTower
//
// Drop-in planning replacement for WipeTower2.
//
// Lifecycle:
//   NeoTower tower(config, region_config, plate_idx, plate_origin,
//                  wiping_matrix, initial_tool);
//   tower.collect_and_plan(print);               // after process() completes
//   tower.generate(wipe_tower_data.tool_changes); // fill WipeTowerData
//
// GCode.cpp query:
//   auto tcr = tower.get_tcr(z_actual, old_tool, new_tool);
// ---------------------------------------------------------------------------
class NeoTower {
public:
    // Signature mirrors WipeTower2 constructor so Print.cpp can switch with
    // minimal diff. plate_idx / plate_origin used for tower position lookup.
    NeoTower(const PrintConfig&                          config,
             const PrintRegionConfig&                    default_region_config,
             int                                         plate_idx,
             Vec3d                                       plate_origin,
             const std::vector<std::vector<float>>&      wiping_matrix,
             size_t                                       initial_tool);

    // -----------------------------------------------------------------------
    // Phase 1 + 2  (call once, after Print::process() completes)
    // -----------------------------------------------------------------------
    void collect_and_plan(const Print& print);

    // NEOTKO_NEOTOWER_TAG_START — hardening P3
    // Validate plan structure after collect_and_plan(). Logs warnings for
    // invariant violations. V1–V5, V7.
    void validate_plan() const;
    // NEOTKO_NEOTOWER_TAG_END

    // NEOTKO_NEOTOWER_TAG s205 (Fase 3) — V14 (frame) + V17 (delta-Z height) slice-time
    // invariants, extracted from generate() into a single named call site. It MUST run
    // inside generate()'s flow, not in validate_plan(): it reads the generate()-local
    // all_events *after* its standalone_plane marking (NeoTower.cpp:1934) and scans the
    // freshly built raw_result — neither is visible to the const validate_plan(). Pure
    // validation: const, log-only, no gcode/behaviour change.
    void validate_result_frame_and_height(
        const std::vector<std::vector<WipeTower::ToolChangeResult>>& raw_result,
        const std::vector<NeoTowerEvent>&                            all_events) const;

    // -----------------------------------------------------------------------
    // Phase 3: fill result with ToolChangeResults.
    // result[layer_idx][slot_idx] mirrors WipeTower2::generate() output layout.
    // -----------------------------------------------------------------------
    void generate(std::vector<std::vector<WipeTower::ToolChangeResult>>& result);
    // NEOTKO_LOCALZ_TAG s355 — FS Local-Z ("Subdivide Mix Layer") toolchanges, generated by the
    // internal tower writer's own Local-Z channel: [plan layer][order of emission]. Positional,
    // NOT keyed: the same (old, new) pair can repeat within a layer (0>1, 1>2, 2>1, 1>3, 3>1, 1>2…).
    const std::vector<std::vector<WipeTower::ToolChangeResult>>& local_z_result() const { return m_local_z_result; }

    // -----------------------------------------------------------------------
    // TCR lookup for GCode.cpp.
    //
    // Key: (z_actual, old_tool, new_tool).
    //   - Real-layer events: z_actual == LayerTools::print_z
    //   - Sublayer events:   z_actual == MultiPassSubLayer::print_z
    //
    // Returns nullopt only on programming error (missing event).
    // GCode.cpp should BOOST_LOG on nullopt.
    // -----------------------------------------------------------------------
    // NEOTKO_NEOTOWER_TAG s102 — `sublayer_ctx`: lookup channel. The last sublayer
    // plane and the real layer share the same µm-quantized Z by design (sub
    // z=0.8798 and real z=0.88 both → 880 µm), so a sub TC and a real TC with the
    // same (old,new) pair produce IDENTICAL keys. One map cannot disambiguate them
    // (s102 finding: the canonical frame TCR was served to sublayer prime lookups →
    // duplicate brim at 0.878/0.880 and orphaned sub purge). Sublayer prime
    // dispatches pass true; real-layer / recovery dispatches keep the default.
    // Resolution falls back to the other channel (logged CROSS_CHANNEL) so legacy
    // behaviour is preserved wherever the channels do not collide.
    // NEOTKO_NEOTOWER_TAG s205-5b.2 — record_consumption: when true (the default,
    // used by every EMITTING dispatch site), a HIT appends the resolved slot to
    // m_shadow_sequence for the runtime consumption/order shadow. PEEK sites
    // (recovery diagnostics / decision guards in GCode.cpp that call get_tcr as a
    // boolean without emitting) MUST pass false so they don't count as an emission.
    std::optional<WipeTower::ToolChangeResult> get_tcr(float  z_actual,
                                                        size_t old_tool,
                                                        size_t new_tool,
                                                        bool   sublayer_ctx = false,
                                                        bool   record_consumption = true) const;

    // -----------------------------------------------------------------------
    // Structural-layer TCR lookup for GCode.cpp.
    //
    // Returns the finish_layer equivalent TCR for a real layer that has no
    // real toolchange (T→T single-filament MP layers). This TCR deposits
    // material in the tower footprint to maintain physical tower integrity
    // between sublayer primes.
    //
    // Key: z_actual only (no tool IDs — structural events always T→T).
    // Returns nullopt if no structural layer was planned at this Z.
    // -----------------------------------------------------------------------
    std::optional<WipeTower::ToolChangeResult> get_finish_layer(float z) const;

    // NEOTKO_NEOTOWER_TAG s240 — consulta MUDA: ¿hay un finish estructural planificado en
    // esta z que todavía NO se haya emitido?
    //
    // `get_finish_layer()` no sirve para preguntar: registra el consumo en
    // m_shadow_sequence y, si falla, escribe `← ERROR` — el marcador cuya ausencia es un
    // invariante del proyecto. Usarlo como sonda contaminaría el censo de sombra y llenaría
    // el log de errores falsos. Esta consulta no escribe nada y no consume nada: resuelve la
    // clave (con redirect) y comprueba si ese slot ya está en el shadow.
    //
    // Existe para el fix de los huecos de Z de §29.7: un plano de sublayer sin cambio de
    // herramienta no visita la torre, así que su relleno estructural hay que pedirlo
    // explícitamente — pero SÓLO si de verdad hay uno pendiente, para no emitirlo dos veces
    // en los planos que sí purgaron.
    bool has_pending_structural(float z) const;

    // NEOTKO_NEOTOWER_TAG s205-5b.2 — runtime consumption/order shadow report.
    // Called once at end of gcode emission (WipeTowerIntegration::finalize). Checks
    // that every emitted TCR maps to exactly one canonical TowerEvent (runtime
    // counterpart of V18's static bijection) and that no canonical entry was
    // double-emitted or skipped; a standalone Bridge never emitted (folded into its
    // merged) is expected → reported as census, not a violation. Also logs the
    // captured empirical emission order (input to 5b.3's per-plane queue). const:
    // reads m_emission_order + the mutable m_shadow_sequence, logs only.
    void finalize_shadow() const;

    // NEOTKO_NEOTOWER_TAG s236 F1 — reserved-vs-used tower depth per plane.
    // Called from finalize_shadow() (the only point where consumption is known).
    // Diagnostic only: const, log-only, changes no geometry. Feeds F2's pruning
    // with a real before/after number. See the definition for the full rationale.
    void report_depth_accounting() const;

    // NEOTKO_NEOTOWER_TAG s240 — V23: cobertura del eje Z por lo REALMENTE EMITIDO.
    // Llamado desde finalize_shadow(), el único punto donde se sabe qué se consumió.
    // Único invariante que mira el lado de la emisión: todos los V1-V22 miran el plan,
    // y el plan puede estar perfecto mientras el gcode deja aire. Separa PLAN_GAP
    // (nadie planificó material ahí) de EMIT_GAP (se planificó y nadie lo despachó).
    // Diagnóstico puro: const, sólo log. Ver la definición para el porqué completo.
    void report_z_coverage() const;

    // NEOTKO_NEOTOWER_TAG s205-5b.2b — record a tower TCR emission that GCode.cpp
    // dispatches OUTSIDE get_tcr()/get_finish_layer() (the get_tcr-MISS → planned-slot
    // fallback, the realign find_if path, orphan-finish emission, and their BBL mirrors).
    // Those sites emit m_result[a][b] directly, so without this the shadow under-counts
    // and flags spurious "phantom" violations (the growth/structural events measured in
    // 5b.2). `a`/`b` are the m_result [li][si] indices (== GCode's m_layer_idx/slot_idx,
    // since m_tool_changes IS m_result); `from_finish` = identity/structural slot (finish
    // channel), `merged` = false for these paths (merged TCRs always resolve via get_tcr).
    // const: appends to the mutable m_shadow_sequence only, like get_tcr().
    void record_shadow_slot(bool merged, bool from_finish, size_t a, size_t b) const;

    // -----------------------------------------------------------------------
    // Accessors replacing WipeTower2 equivalents in Print.cpp / GCode.cpp
    // -----------------------------------------------------------------------
    // Plugs of the optional private tower type (nttPrivate). Its sources are not part of the
    // public tree; without them these are no-ops (end of NeoTower.cpp) and the type is never
    // selectable. Keys, order and toolchanges stay exactly NeoTower's.
    static bool is_private_tower(const PrintConfig& config);
    // Right after generate(). `result` is refreshed from m_result.
    void private_rewrite(std::vector<std::vector<WipeTower::ToolChangeResult>>& result);
    // Called by the dispatch for EVERY emitted TCR; returns the TCR to emit (priv_z set when
    // it must be emitted at another Z). Identity without the private tower. Stateful: call
    // exactly once per emission, never to peek.
    WipeTower::ToolChangeResult private_place(const WipeTower::ToolChangeResult& tcr) const;
    // Start of every G-code export.
    void private_begin_emission() const;
    // End-of-print summary (WIPETOWER channel).
    void private_report() const;
    // append_tcr / append_tcr2: true when the nozzle must stay at the toolchange Z instead of
    // travelling back to the object Z (the writer's Z is updated).
    static bool private_keeps_nozzle_up(const PrintConfig& config, GCodeWriter& writer, const std::string& tcr_gcode, double z, double current_z);
    // append_tcr2: true when the outgoing tool arrives at the tower retracted.
    static bool private_dry_arrival(const PrintConfig& config, GCodeWriter& writer, const WipeTower::ToolChangeResult& tcr, int new_extruder_id, bool needs_toolchange);
    struct PrivateRuntime;

    float get_depth()      const { return m_plan.tower_depth; }
    float get_width()      const { return m_plan.tower_width; }
    float get_brim_width() const { return m_brim_width; }
    float get_height()     const;
    float get_x()          const { return m_plan.tower_x; }
    float get_y()          const { return m_plan.tower_y; }
    int   get_number_of_toolchanges() const { return m_num_toolchanges; }
    const std::vector<float>& get_used_filament() const { return m_used_filament; }

    // Returns true when the config key neotko_wipe_tower is true.
    // Used by Print.cpp / GCode.cpp to choose between NeoTower and WipeTower2.
    static bool is_enabled(const PrintConfig& config);

    // NEOTKO_NEOTOWER_TAG s103-bd — "box-in-drawer": extra width the REAL tower
    // box grows by (2·perimeter_width; 0 when NeoTower disabled). Every plate
    // footprint consumer in Print.cpp must add this to prime_tower_width.
    static float box_drawer_extra_width(const PrintConfig& config);

    // NEOTKO_NEOTOWER_TAG — independencia de torres (18-nov-2026). Huella de la torre en la capa 1
    // (esquinas + cono de estabilización) para NeoTower, con el cajón incluido. Era el cuerpo
    // de Print::first_layer_wipe_tower_corners; vive aquí para que esa función de Snapmaker pueda
    // cambiarse entera al portar (2.4.1 pasa a bbx/rib_offset). Usa el cono de NeoWipeTower.
    static Points first_layer_corners(const PrintConfig& config, double tower_depth, double tower_height,
                                      double brim_width, int plate_index, const Vec3d& plate_origin);

private:
    // -----------------------------------------------------------------------
    // Phase 1 — internal
    // Walks ToolOrdering + m_multipass_sublayers, builds m_events.
    // -----------------------------------------------------------------------
    void collect_all_events(const Print& print);

    // -----------------------------------------------------------------------
    // Phase 2 — internal
    // Groups m_events into m_plan.layers with correct slot Z/height assignment.
    // -----------------------------------------------------------------------
    void plan();

    // Compute required wipe depth (mm) for a given volume, slot height, tower width.
    float wipe_depth_for_volume(float wipe_volume, float slot_height) const;

    // Slot height for sublayer events.
    // Returns max(0.04f, min(m_min_layer_height, layer_height * 0.4f))
    float sublayer_slot_height(float nominal_layer_height) const;

    // NEOTKO_NEOTOWER_TAG s158 — single source of truth for a toolchange's purge
    // volume. Collapses the historically-divergent wipe_volume sites (real body TC
    // vs sandwich/ColorStitch sublayer) into one rule:
    //   non-sandwich (body) → physical flush matrix (scalar floor if OOB) — byte-identical to pre-s158
    //   sandwich, old==new  → prime_floor (the knob) — unchanged
    //   sandwich, old!=new  → max(prime_floor, physical) — the unification
    // The sandwich max() is the fix for the ColorStitch/MultiPass under-purge (a real
    // colour change in a sublayer used to reserve only the knob → single starved wipe
    // line → speed ramp never developed → hot-end choke). prime_floor doubles as the
    // scalar fallback so each caller reproduces its own pre-s158 result exactly.
    float resolve_wipe_volume(int old_tool, int new_tool,
                              bool sandwich_ctx, float prime_floor) const;

    // -----------------------------------------------------------------------
    // Lookup key encoding
    // key = round(z_actual * 1000) * 10000 + old_tool * 100 + new_tool
    // Quantizes z to 1 µm. Supports up to 99 physical tools.
    // -----------------------------------------------------------------------
    static uint64_t make_key(float z_actual, size_t old_tool, size_t new_tool);

    // -----------------------------------------------------------------------
    // State
    // -----------------------------------------------------------------------

    const PrintConfig*                     m_print_config    = nullptr;
    const PrintRegionConfig*               m_region_config   = nullptr;

    // NEOTKO_GCODE_REPROCESSOR: cached from the Print in collect_and_plan() (neotko_libre_mode
    // lives on PrintObjectConfig, not reachable from m_print_config), threaded into the
    // NeoWipeTower it constructs in generate() so LibreMode can skip its M220 S100 toolchange
    // reset the same way the Classic WipeTower2 path does.
    bool                                   m_neotko_libre_mode = false;

    // plate_idx and plate_origin stored for WipeTower2 construction in generate().
    int                                    m_plate_idx       = 0;
    Vec3d                                  m_plate_origin    = Vec3d::Zero();

    // Wipe volume matrix [old_tool][new_tool] mm³, pre-multiplied by flush_multiplier.
    std::vector<std::vector<float>>        m_wipe_volumes;

    // NEOTKO_NEOTOWER_TAG s160c — multipass_prime_volume knob (max over MP regions),
    // computed in collect_all_events. Stored so generate()'s bridge-TC plan_toolchange
    // sites can feed it as the resolve_wipe_volume() floor (same unification s158 gave
    // the sublayer scheduler). Without this, bridges hardcoded 0.f → tiny purge.
    float                                  m_mp_prime_vol    = 0.f;

    size_t                                 m_initial_tool    = 0;
    // NEOTKO_NEOTOWER_TAG s351 — herramienta con la que GCode arranca el writer (dueño único:
    // gcode_initial_writer_tool() en collect_all_events). generate() la usa cuando el primer
    // cambio de la impresión es de una subcapa por debajo del primer plano real (NEOTOWER.md §35).
    size_t                                 m_gcode_initial_tool = (size_t)-1;

    // Phase 1 output.
    // NEOTKO_NEOTOWER_TAG_START — hardening P5
    // Separated event channels:
    //   m_events:        ONLY real TCs (old_tool != new_tool). Indexed by m_tcr_index.
    //   m_growth_events: ONLY identity events (old_tool == new_tool). Indexed by
    //                    m_finish_layer_index.
    // Invariant: every event is in exactly one bucket. validate_plan() V8 checks this.
    std::vector<NeoTowerEvent>             m_events;
    std::vector<NeoTowerEvent>             m_growth_events;
    // NEOTKO_NEOTOWER_TAG_END

    // Phase 2 output.
    NeoTowerPlan                           m_plan;

    // Phase 3 output — m_result[layer_idx][slot_idx].
    std::vector<std::vector<WipeTower::ToolChangeResult>> m_result;
    // NEOTKO_LOCALZ_TAG s355 — see local_z_result(). m_local_z_tcs: what collect_all_events
    // learned per real layer (key = z in µm), fed to the writer in generate().
    struct LocalZLayer { float z = 0.f; std::vector<std::pair<unsigned int, unsigned int>> tcs; };
    std::vector<std::vector<WipeTower::ToolChangeResult>> m_local_z_result;
    std::map<uint64_t, LocalZLayer>                       m_local_z_tcs;

    // NEOTKO_NEOTOWER_TAG s205-5b.1 — canonical emission-ordered TCR list, a
    // faithful shadow of the five lookup maps (built in generate() alongside them).
    // Data-only in 5b.1; V18 (validate_plan) checks it is a bijection of the maps.
    std::vector<TowerEvent>                m_emission_order;

    // NEOTKO_NEOTOWER_TAG s205-5b.2 — runtime shadow: the ordered slots that
    // get_tcr()/get_finish_layer() actually emitted (mutable so the const lookups
    // can append). Reset in generate(); consumed by finalize_shadow().
    mutable std::vector<ShadowSlot>        m_shadow_sequence;

    // O(1) TCR lookup: make_key(...) → {layer_idx, slot_idx} into m_result.
    // NEOTKO_NEOTOWER_TAG s102 — dual channel: m_tcr_index holds REAL-layer TCs,
    // m_tcr_index_sub holds sublayer TCs (ev.is_sublayer). The last sub plane and
    // the real plane quantize to the same µm, so the same (z_um, old, new) key can
    // legitimately exist in BOTH channels pointing at different TCRs (Hallazgo VII
    // collision, s102). get_tcr() picks the channel from its sublayer_ctx argument
    // and cross-falls-back. V16 detects collisions WITHIN a channel (still bugs).
    std::unordered_map<uint64_t, std::pair<size_t, size_t>> m_tcr_index;
    std::unordered_map<uint64_t, std::pair<size_t, size_t>> m_tcr_index_sub;

    // O(1) structural-layer lookup: z_um → {layer_idx, slot_idx} into m_result.
    // Only populated for structural events (old_tool == new_tool, !is_sublayer).
    std::unordered_map<uint64_t, std::pair<size_t, size_t>> m_finish_layer_index;

    // NEOTKO_MPSCHEDULER_TAG — Z redirect for scheduler-fused events.
    // When the scheduler merges multiple sublayer events at distinct z_actual
    // into a single NeoTowerEvent at z_max, GCode still calls get_tcr() with
    // each original z_actual. This map redirects those lookups.
    // key: make_key(z_original, old, new) → value: make_key(z_fused, old, new)
    std::unordered_map<uint64_t, uint64_t> m_z_redirect;
    // Same for identity events: z_um(z_original) → z_um(z_fused)
    std::unordered_map<uint64_t, uint64_t> m_z_redirect_finish;

    // NEOTKO_NEOTOWER_TAG — bridge merged TCRs.
    // When a bridge TC exists (chain_tool ≠ ev.old_tool), generate() produces
    // slot[i]=bridge(chain→old) and slot[i+1]=real(old→new) at the same wt2_li.
    // GCode calls get_tcr(z, chain_tool, new_tool) in one shot — it doesn't know
    // to call the bridge first.  We synthesize a merged TCR: initial=chain_tool,
    // new_tool=real.new_tool, gcode=bridge.gcode+real.gcode.
    // key: make_key(z, bridge.from_tool, real.new_tool) → index into m_merged_tcrs.
    std::vector<WipeTower::ToolChangeResult>      m_merged_tcrs;
    // Emission-time state of the optional private tower (null = off).
    std::shared_ptr<PrivateRuntime>               m_private;
    std::unordered_map<uint64_t, size_t>          m_merged_index;

    // Statistics (populated during generate()).
    int                m_num_toolchanges = 0;
    std::vector<float> m_used_filament;
    float              m_brim_width      = 0.f;

    // NEOTKO_NEOTOWER_TAG s236 F1 — depth accounting. The tower's footprint is
    // set by the single deepest plan layer, and that depth is the SUM of every
    // toolchange slot reserved on it. Slots are reserved for the speculative
    // cross-product (every (old,new) pair a plane MIGHT need, because the
    // grouping order is only resolved at emission time), so a plane can reserve
    // several slots it never uses — and the depth was already committed.
    // Captured here so finalize_shadow(), which is the one place that knows what
    // was ACTUALLY consumed, can report reserved-vs-used per plane.
    // Measurement only: nothing reads this to change geometry.
    // Indexed by plan-layer index (li) — the same li TowerEvent carries, so the
    // accounting never has to match floats.
    std::vector<float> m_depth_by_li;

    // Geometry constants extracted from config at construction.
    float m_nozzle_diameter    = 0.4f;
    float m_filament_diameter  = 1.75f;
    float m_perimeter_width    = 0.5f;
    float m_min_layer_height   = 0.04f;
};

} // namespace Slic3r

// NEOTKO_NEOTOWER_TAG_END
