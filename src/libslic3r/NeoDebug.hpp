#ifndef slic3r_NeoDebug_hpp_
#define slic3r_NeoDebug_hpp_

// NEOTKO_DEBUG_TAG_START
// Centralised debug infrastructure for all Neotko features. Extracted into a
// standalone TU during the Snapmaker 2.3.4 port so NeoTower (and later the
// Sandwich engine) can use the debug channels without pulling in ColorStitch.
// Env vars (set before launching the slicer):
//   ORCA_DEBUG_COLORSTITCH     — Surface ColorStitch assign/group logic
//   ORCA_DEBUG_MULTIPASS    — MultiPass CAMINO 1/2 fill generation
//   ORCA_DEBUG_PENULTIMATE  — Penultimate surface classification pipeline
//   ORCA_DEBUG_TOOLORDER    — ToolOrdering ColorStitch/MultiPass extruder registration
//   ORCA_DEBUG_ZBLEND       — ZBlend sub-layer computation
//   ORCA_DEBUG_WIPETOWER    — NeoTower planner / wipe tower
//   ORCA_DEBUG_PROFILE      — Surface Effect Profile / 3D Painter pipeline
//   ORCA_DEBUG_DISPATCH     — extrude_entity dispatch trace
//   ORCA_DEBUG_BOTTOM       — Bottom-surface sandwich: surface classification + role gate (WIP, Fase 0)
//   ORCA_DEBUG_REALCOLOR    — RealColor GCode Viewer: GPU capability probe + depth-peel/accum pipeline (s163)
//   ORCA_DEBUG_TEXTUREBUMP  — Texture Bump Mapping: table build + slope-limiter (see docs/ATTRIBUTION_TEXTURE_BUMP.md)
//   ORCA_DEBUG_ZBUMP        — ZBump (Top Surface bump): height map build + top-fill sampling (see docs/WIP/ZBUMP_TOP_SURFACE_PLAN.md)
//   ORCA_DEBUG_WAVESUPPORT  — NEOTKO_WAVESUPPORT_TAG: WaveSupport zone/footprint generation (see docs/FUTURE/WAVESUPPORT_PLAN.md)
//   ORCA_DEBUG_WAVEROOF     — NEOTKO_WAVESUPPORT_TAG: Wave-Huygens roof algorithm (wavefronts, convergence) (see docs/FUTURE/WAVESUPPORT_PLAN.md)
//   ORCA_DEBUG_NEOSTITCH    — NEOTKO_NEOSTITCH_TAG: Z-Stitch Interlock notch/fill signal + junction walk (see docs/FUTURE/NEOSTITCH_PLAN.md)
//   ORCA_DEBUG_XOBJ         — NEOTKO_XOBJ_TAG: cross-object support avoidance occupancy (see docs/FUTURE/CROSS_OBJECT_SUPPORT_PREPLAN.md)
//   ORCA_DEBUG_SUPPORTZONES — NEOTKO_SUPPORTZONES_TAG: geometría del pilar de Zonas de Soporte
//                             (parche, recorte, borde, anillos) + volcado OBJ del sólido
//   ORCA_DEBUG_GRAVITY      — NEOTKO_GRAVITY_TAG: real floor per object/layer + bridge reclassification diagnostics (see docs/FUTURE/GRAVITY_MASTER_PLAN.md)
//   ORCA_DEBUG_NEOSTROKE    — NEOTKO_NEOSTROKE_TAG s335: NeoStroke. 🚨 Este canal NO es sólo un log:
//                             es la SEGUNDA LLAVE que desbloquea el generador (la primera es
//                             LibreMode). Sin él, `wall_generator = NeoStroke` ni sale en el
//                             desplegable ni se despacha. Ver docs/NEOSTROKE.md §14.
//   ORCA_DEBUG_VNOZZLE      — NEOTKO_VNOZZLE_TAG: virtual nozzles (docs/FUTURE/MIXED_NOZZLE_02_04_PLAN.md)
//   ORCA_DEBUG_ALL          — Enable every channel at once
//
// NEOTKO_NEODEBUG_CONSOLE_TAG s285 — logs now live in their own folder:
//   /tmp/neotko_logs/<channel>.log      (was /tmp/neotko_<channel>.log)
// The folder is created on demand and is the only place NeoDebug ever writes, so the logs no
// longer sit mixed in with everything else the user is testing in /tmp. See
// docs/FUTURE/NEODEBUG_CONSOLE_PLAN.md.

#include <string>

namespace Slic3r {

namespace NeoDebug {
    enum Channel : int {
        COLORSTITCH = 0,
        MULTIPASS   = 1,
        PENULTIMATE = 2,
        TOOLORDER   = 3,
        ZBLEND      = 4,
        WIPETOWER   = 5,
        PROFILE     = 6, // NEOTKO_PROFILE_TAG
        DISPATCH    = 7, // NEOTKO_NEOARACHNE_TAG s95 — extrude_entity dispatch trace
        BOTTOM      = 8, // NEOTKO_BOTTOM_TAG — bottom-surface sandwich (WIP, Fase 0)
        REALCOLOR   = 9, // NEOTKO_REALCOLOR_TAG — RealColor GPU capability probe + render pipeline
        TEXTUREBUMP = 10, // NEOTKO_TEXTUREBUMP_TAG — Texture Bump Mapping table build + slope-limiter
        ZBUMP       = 11, // NEOTKO_ZBUMP_TAG — ZBump (Top Surface) height map build + top-fill sampling
        WAVESUPPORT = 12, // NEOTKO_WAVESUPPORT_TAG — WaveSupport zone/footprint generation (dedicated support branch)
        WAVEROOF    = 13, // NEOTKO_WAVESUPPORT_TAG — Wave-Huygens roof algorithm (wavefronts, points/wavefront, timing)
        NEOSTITCH   = 14, // NEOTKO_NEOSTITCH_TAG — Z-Stitch Interlock notch/fill signal + junction walk
        CONTACT     = 15, // NEOTKO_CONTACT_TAG s224 — instance contact/floating detector (C1)
        XOBJ        = 16, // NEOTKO_XOBJ_TAG s225 — cross-object support avoidance (occupancy builder + injection)
        GRAVITY     = 17, // NEOTKO_GRAVITY_TAG s226 — real floor / bridge reclassification (see docs/FUTURE/GRAVITY_MASTER_PLAN.md)
        SHADING     = 18, // NEOTKO_SMOOTHNORMALS_TAG s229 — 3D view shading: live tuning panel + normal debug views
        FLUTTERDARK = 19, // NEOTKO_FLUTTERDARK_TAG s252 — dark mode of Snapmaker's Flutter pages:
                          // which palette class was detected in the bundle this user happens to
                          // have, and whether it was patched or left light.
        INFILL      = 20, // NeotkoLIBRE_DBG s133 — SurfaceFill pre-list / fill loop. Was writing
                          // straight to /tmp/neotko_infill.log from Fill.cpp with its own getenv,
                          // outside NeoDebug entirely; folded in for the console (s285) so it can
                          // be switched, sized and cleared like every other channel.
        SUPPORTZONES = 21, // NEOTKO_SUPPORTZONES_TAG s289 — geometría del pilar: qué parche se
                          // tomó, cómo se recortó, dónde está el borde y qué sólido salió. Existe
                          // para no tener que exportar un 3mf cada vez que una huella sale rara.
        NEOSTROKE   = 22, // NEOTKO_NEOSTROKE_TAG s335 — la sonda `[NS]` por capa (islas, trazos,
                          // caminos, hueco sin cubrir, solape, y los anchos que salieron), que
                          // hasta s334 se colaba por DISPATCH. Y, además del log, la llave de
                          // depuración del generador: ver la nota de arriba.
        PRINTORDER  = 23, // NEOTKO_PRINTORDER_TAG 2_49 — manual print order: plate order and,
                          // per layer and tool pass, the order actually emitted.
        FRAMEPROBE  = 24, // NEOTKO_FRAMEPROBE_TAG 4-nov — tiempo de cada fotograma del 3D (una línea por
                          // fotograma) + contador amarillo en pantalla. Como GRAVITY: arranca APAGADO
                          // incluso con ORCA_DEBUG_ALL; se enciende con su casilla o ORCA_DEBUG_FRAMEPROBE.
        LZRING      = 25, // optional private Local-Z extension: its plan/emission/tower probe AND its
                          // switch (it changes the G-code). Like GRAVITY it starts OFF even with ORCA_DEBUG_ALL.
        VNOZZLE     = 26, // NEOTKO_VNOZZLE_TAG — «Virtual nozzles»: per-tool substitution, width
                          // scaling decisions (kept / scaled / clamped) and the validate warnings.
        CH_COUNT    = 27
    };
    // NEOTKO_SMOOTHNORMALS_TAG s229 — gate for the on-screen render tuning panels (RealColor and
    // Shading), as opposed to log channels. Deliberately NOT covered by ORCA_DEBUG_ALL: that var
    // exists to open every log firehose at once, and someone turning it on to capture a log should
    // not suddenly get floating ImGui windows sitting on top of their model. One var for both
    // panels, since they are the same job (poking at the renderer) from two different views.
    //   ORCA_DEBUG_RENDER=1
    bool render_panels_enabled();

    // NEOTKO_NEODEBUG_CONSOLE_TAG s285 — gate for the NeoDebug console window (the floating
    // channel switchboard). Opened by ORCA_DEBUG_ALL, which is what the user actually launches
    // with, plus ORCA_DEBUG_RENDER so a single-channel session can reach it too. This is a
    // deliberate exception to the s229 rule above: that rule exists so ORCA_DEBUG_ALL doesn't
    // drop *renderer tuning* panels on top of the model. The console is the opposite — it is the
    // control surface for the very firehose ORCA_DEBUG_ALL just opened.
    bool console_enabled();

    // Returns true if the channel should write right now: its own switch is on AND logging is
    // not paused. Reads two atomics; safe to call from any thread at any time.
    // NEOTKO_NEODEBUG_CONSOLE_TAG s285 — this used to latch its answer in a static array on first
    // call, which made live toggling impossible. It no longer caches: the env vars are read once
    // into the switch state at startup, and after that the state is the truth.
    bool enabled(Channel c);

    // ---- NEOTKO_NEODEBUG_CONSOLE_TAG s285 — live control (used by the console window) ---------
    // Channel switch, independent of the pause state. is_enabled() answers "is this channel
    // armed", enabled() answers "is it writing right now".
    bool  is_enabled(Channel c);
    void  set_enabled(Channel c, bool on);
    // Global pause. While paused every channel is silent, including the session banner, and the
    // switches keep their positions. This is the stop/resume of the console.
    bool  paused();
    void  set_paused(bool on);
    // ---- files ------------------------------------------------------------------------------
    const char* channel_name(Channel c);   // "WAVESUPPORT"
    std::string log_dir();                 // "/tmp/neotko_logs"
    std::string log_path(Channel c);       // "/tmp/neotko_logs/wavesupport.log"
    long long   log_size(Channel c);       // bytes, or -1 if the file doesn't exist
    void        clear(Channel c);          // truncate one log
    void        clear_all();               // truncate every log
    // Append msg + newline to the channel's log file (thread-safe).
    void write(Channel c, const std::string& msg);
    // NEOTKO_DEBUG_TAG s79h — write a session banner to ALL active channels.
    // Used at the start of each slice to separate test runs in append-mode logs
    // (otherwise multiple slices in the same Orca process all concatenate without
    // delimiter, making post-mortem triage hard). `tag` is a short caller-supplied
    // identifier (e.g. "collect_and_plan", plate index, 3mf basename if available).
    // Banner format:  =============  [HH:MM:SS] SLICE #N  tag  =============
    // N is a process-wide monotonic counter.
    void write_session_banner(const std::string& tag);
} // namespace NeoDebug

} // namespace Slic3r
// NEOTKO_DEBUG_TAG_END

#endif // slic3r_NeoDebug_hpp_
