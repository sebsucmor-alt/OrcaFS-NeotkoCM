// Configuration store of Slic3r.
//
// The configuration store is either static or dynamic.
// DynamicPrintConfig is used mainly at the user interface. while the StaticPrintConfig is used
// during the slicing and the g-code generation.
//
// The classes derived from StaticPrintConfig form a following hierarchy.
//
// FullPrintConfig
//    PrintObjectConfig
//    PrintRegionConfig
//    PrintConfig
//        GCodeConfig
//

#ifndef slic3r_PrintConfig_hpp_
#define slic3r_PrintConfig_hpp_

#include "libslic3r.h"
#include "Config.hpp"
#include "Polygon.hpp"
#include <boost/preprocessor/facilities/empty.hpp>
#include <boost/preprocessor/punctuation/comma_if.hpp>
#include <boost/preprocessor/seq/for_each.hpp>
#include <boost/preprocessor/seq/for_each_i.hpp>
#include <boost/preprocessor/stringize.hpp>
#include <boost/preprocessor/tuple/elem.hpp>
#include <boost/preprocessor/tuple/to_seq.hpp>

namespace Slic3r {

// NEOTKO_COLORSTITCH_TAG — ángulo de relleno por defecto de una banda ColorStitch.
// DUEÑO ÚNICO del valor. Lo leen: el default de `interlayer_colormix_angle`
// (PrintConfig.cpp), el fallback del panel del gizmo (GLGizmoColorStitchPainter.cpp)
// y el fallback del weave preview (ColorStitchPaintPreview.cpp). Antes eran tres -1
// hardcodeados e independientes, y ESA fue la causa del bug del ángulo: con -1 el
// motor deja `is_using_template_angle` a false y FillBase.cpp suma +90° en las capas
// impares (45/135), mientras el preview dibujaba 45 fijo → Prepare no casaba con el
// gcode justo en la mitad de las bandas.
// COLORSTITCH_ANGLE_AUTO (-1) SIGUE siendo válido y se comporta igual que siempre
// (el relleno alterna por capa). Deja de ser el default porque no se puede
// previsualizar: el ángulo real cambia DENTRO de la propia banda, así que ningún
// valor único es cierto. El preview marca esas bandas parpadeando entre las dos
// direcciones en vez de mentir con una.
static constexpr int COLORSTITCH_DEFAULT_ANGLE_DEG = 45;
static constexpr int COLORSTITCH_ANGLE_AUTO        = -1;

// NEOTKO_COLORSTITCH_TAG — ColorStitch surface target (which role(s) the effect applies to).
//   0 = Both, 1 = Top only, 2 = Penultimate only.
static constexpr int kColormixSurface_Both        = 0;
static constexpr int kColormixSurface_Top         = 1;
static constexpr int kColormixSurface_Penultimate = 2;

// NEOTKO_COLORSTITCH_TAG — s58 lane distribution mode (Sandwich engine, Fase 2).
// Controls how ColorStitch (and PathBlend) maps pattern slots to extrusion lines.
// Consumed via the `surface_color_mix_lane_mode` per-region config key.
//   0 = Default     — slot = path_idx % n_slots  (legacy behaviour)
//   1 = GeoSort     — sort lines by perpendicular projection, slot = ord % n_slots
//   2 = LaneQuant   — slot = quantized lane(midpoint) % n_slots
//   3 = DirCluster  — cluster lines by dominant direction, apply LaneQuant per cluster
static constexpr int kLaneMode_Default    = 0;
static constexpr int kLaneMode_GeoSort    = 1;
static constexpr int kLaneMode_LaneQuant  = 2;
static constexpr int kLaneMode_DirCluster = 3;
// NEOTKO_COLORSTITCH_TAG_END

// NEOTKO_NEOWEAVING_TAG_START — Neoweaving enums (interlayer Z-zigzag / angle lock)
enum class NeoweaveMode {
    Wave,    // continuous triangular-wave oscillation along the path
    Linear   // per-line linear ramp: each line tilts from -amp to +amp (alternating)
};

enum class NeoweaveFilter {
    All,      // affects all solid infill (top, penultimate, bottom internal)
    TopOnly   // only affects top layers (stTop + stPenultimateInternalSolid)
};

// NEOTKO_NEOWEAVING_PORT_TAG — per-object infill override (ported from FULLSPECTRUM095
// ColorStitch.hpp, WAVESUPPORT_PLAN.md Fase 1). Tristate so an object can force infill
// neoweaving on/off regardless of the global interlayer_neoweave_enabled preset value.
enum class InfillNeoweaveOverride {
    Inherit,  // use global interlayer_neoweave_enabled
    Enable,   // force-enable for this object
    Disable   // force-disable for this object
};
// NEOTKO_NEOWEAVING_TAG_END

enum GCodeFlavor : unsigned char {
    gcfMarlinLegacy, gcfKlipper, gcfRepRapFirmware, gcfMarlinFirmware, gcfRepRapSprinter, gcfRepetier, gcfTeacup, gcfMakerWare, gcfSailfish, gcfMach3, gcfMachinekit,
    gcfSmoothie, gcfNoExtrusion
};


enum class FuzzySkinType {
    None,
    External,
    All,
    AllWalls,
};

enum class FuzzySkinMode {
    Displacement,
    Extrusion,
    Combined,
};

enum class NoiseType {
    Classic,
    Perlin,
    Billow,
    RidgedMulti,
    Voronoi,
};

// NEOTKO_TEXTUREBUMP_TAG — same shape as FuzzySkinType (None/External/All/AllWalls), kept as its
// own enum so Texture Bump never shares storage/behaviour with Fuzzy Skin's existing config.
enum class TextureBumpType {
    None,
    External,
    All,
    AllWalls,
};

enum class TextureProjectionMode {
    Planar,
    Cylindrical,
    Spherical,
    Cubic,
};

enum class TextureProjectionAxis {
    X,
    Y,
    Z,
};

// NEOTKO_NEOSTITCH_TAG — Z-Stitch Interlock target wall (docs/FUTURE/NEOSTITCH_PLAN.md §3.2).
// Kept as its own enum family, not reused from FuzzySkinType/TextureBumpType -- same convention.
enum class NeoStitchTarget {
    Disabled,
    Outermost,
    SecondWall,
    ThirdWall,
    Innermost,
};

enum PrintHostType {
    htPrusaLink, htPrusaConnect, htOctoPrint, htDuet, htFlashAir, htAstroBox, htRepetier, htMKS, htESP3D, htCrealityPrint, htObico, htFlashforge, htSimplyPrint, htElegooLink, htMoonRaker_mqtt, htMoonRaker, 
};

enum AuthorizationType {
    atKeyPassword, atUserPassword
};

enum InfillPattern : int {
    ipMonotonic, ipMonotonicLine,
    ipRectilinear, ipAlignedRectilinear, ipZigZag, ipCrossZag, ipLockedZag,
    ipLine, ipGrid,
    ipTriangles, ipStars,
    ipCubic, ipAdaptiveCubic, ipQuarterCubic, ipSupportCubic, ipLightning,
    ipHoneycomb, ip3DHoneycomb, ipLateralHoneycomb, ipLateralLattice,
    ipCrossHatch, ipTpmsD, ipTpmsFK, ipGyroid,
    ipConcentric, ipHilbertCurve, ipArchimedeanChords, ipOctagramSpiral,
    ipSupportBase, ipConcentricInternal,
    ipCount,
};

enum class IroningType {
    NoIroning,
    TopSurfaces,
    TopmostOnly,
    AllSolid,
    Count,
};

//BBS
enum class WallInfillOrder {
    InnerOuterInfill,
    OuterInnerInfill,
    InfillInnerOuter,
    InfillOuterInner,
    InnerOuterInnerInfill,
    Count,
};

// BBS
enum class WallSequence {
    InnerOuter,
    OuterInner,
    InnerOuterInner,
    Count,
};

// Orca
enum class WallDirection
{
    Auto,
    CounterClockwise,
    Clockwise,
    Count,
};

//BBS
enum class PrintSequence {
    ByLayer,
    ByObject,
    ByDefault,
    Count,
};

enum class PrintOrder
{
    Default,
    AsObjectList,
    Count,
};

enum class SlicingMode
{
    // Regular, applying ClipperLib::pftNonZero rule when creating ExPolygons.
    Regular,
    // Compatible with 3DLabPrint models, applying ClipperLib::pftEvenOdd rule when creating ExPolygons.
    EvenOdd,
    // Orienting all contours CCW, thus closing all holes.
    CloseHoles,
};

enum SupportMaterialPattern {
    smpDefault,
    smpRectilinear, smpRectilinearGrid, smpHoneycomb,
    smpLightning,
    smpNone,
};

enum SupportMaterialStyle {
    smsDefault, smsGrid, smsSnug, smsTreeSlim, smsTreeStrong, smsTreeHybrid, smsTreeOrganic,
};

enum LongRectrationLevel
{
    Disabled=0,
    EnableMachine,
    EnableFilament
};

enum SupportMaterialInterfacePattern {
    smipAuto, smipRectilinear, smipConcentric, smipRectilinearInterlaced, smipGrid,
    smipWave // NEOTKO_WAVESUPPORT_TAG_UI — WAVESUPPORT_PLAN.md Fase 4b: Wave-Huygens roof, honoured
             // only by SupportType::stWaveSupport (wavesupport_generate_toolpaths). Appended last so
             // existing serialized indices are unchanged.
};

// NEOTKO_WAVESUPPORT_TAG_VARIANTS — WAVESUPPORT_PLAN.md Fase 4d. Config-layer mirrors of
// FillWaveRoof's WaveRoofShape / WaveRoofPattern (translated in wavesupport_generate_toolpaths,
// same idiom as smip*→ip*). Own Tier-B keys, isolated from stable support.
// 1st level — the roof SHAPE (visually distinct):
enum SupportMaterialWaveRoofPattern {
    smwrpConcentric, smwrpWave
};
// 2nd level — the print ORDER/stitching (same geometry, different traversal):
enum SupportMaterialWaveRoofOrder {
    smwroSmart, smwroZigZag, smwroMonotonic
};

// BBS
enum SupportType {
    stNormalAuto, stTreeAuto, stNormal, stTree,
    // NEOTKO_WAVESUPPORT_TAG — WAVESUPPORT_PLAN.md Fase 2 (revised): WaveSupport is its own Type,
    // not a support_style value under Normal — architecturally it deserves the same standing as
    // Tree (its own dedicated engine/options, not a variant nested inside another Type's Style
    // combo). Appended at the end to preserve existing enum ints. Audited (2026-07-11): zero
    // `switch` statements over SupportType/support_type in the whole tree; the ~9 real comparison
    // sites are plain `if`/`==` checks that degrade safely for an unhandled value (grep for
    // "support_type.value ==" / "support_type ==" across src/ to re-verify if this drifts).
    // Gated behind LibreMode in the UI (Tab.cpp); dispatched in
    // PrintObject::_generate_support_material() alongside is_tree(), not nested under it.
    stWaveSupport,
};
inline bool is_tree(SupportType stype)
{
    return std::set<SupportType>{stTreeAuto, stTree}.count(stype) != 0;
};
inline bool is_tree_slim(SupportType type, SupportMaterialStyle style)
{
    return is_tree(type) && style==smsTreeSlim;
};
inline bool is_auto(SupportType stype)
{
    return std::set<SupportType>{stNormalAuto, stTreeAuto}.count(stype) != 0;
};

enum SeamPosition {
    spNearest, spAligned, spAlignedBack, spRear, spRandom
};

// Orca
enum class SeamScarfType {
    None,
    External,
    All,
};

// Orca
enum EnsureVerticalShellThickness {
    evstNone,
    evstCriticalOnly,
    evstModerate,
    evstAll,
};

//Orca
enum InternalBridgeFilter {
    ibfDisabled, ibfLimited, ibfNofilter
};

//Orca
enum EnableExtraBridgeLayer {
    eblDisabled, eblExternalBridgeOnly, eblInternalBridgeOnly, eblApplyToAll
};

//Orca
enum GapFillTarget {
     gftEverywhere, gftTopBottom, gftNowhere
 };


enum LiftType {
    NormalLift,
    SpiralLift,
    LazyLift
};

enum SLAMaterial {
    slamTough,
    slamFlex,
    slamCasting,
    slamDental,
    slamHeatResistant,
};

enum SLADisplayOrientation {
    sladoLandscape,
    sladoPortrait
};

enum SLAPillarConnectionMode {
    slapcmZigZag,
    slapcmCross,
    slapcmDynamic
};

enum BrimType {
    btAutoBrim,  // BBS
    btEar, // Orca
    btPainted,  // BBS
    btOuterOnly,
    btInnerOnly,
    btOuterAndInner,
    btNoBrim,
};

enum TimelapseType : int {
    tlTraditional = 0,
    tlSmooth
};

enum SkirtType {
    stCombined, stPerObject
};

enum DraftShield {
    dsDisabled, dsEnabled
};

enum class PerimeterGeneratorType
{
    // Classic perimeter generator using Clipper offsets with constant extrusion width.
    Classic,
    // Perimeter generator with variable extrusion width based on the paper
    // "A framework for adaptive width control of dense contour-parallel toolpaths in fused deposition modeling" ported from Cura.
    Arachne,
    // NEOTKO_NEOARACHNE_TAG Inc0 (port s134) — Neotko Hybrid wall generator: Classic owns the outer
    // perimeter, Arachne owns the integrated interior (inner walls + gap-fill). Inc 0 ports only the
    // enum value; dispatch is a passthrough to Classic until the engine lands in Inc 2.
    NeoArachne,
    // NEOTKO_NEOSTROKE_TAG s332 — NeoStroke como generador propio: interior planificado POR TRAZOS
    // (esqueleto de la isla, k lineas por trazo, ancho continuo) con el muro exterior de Classic.
    // Equivale a NeoArachne con outer = Classic e inner_walls = NeoStroke, pero sin obligar a pasar
    // por el panel de la v3 ni por LibreMode. 🚨 Va AL FINAL del enum: el valor entero de los
    // anteriores no puede moverse o los perfiles guardados cambian de generador al abrirse.
    NeoStroke
};

// NEOTKO_NEOARACHNE_TAG Inc1 (port s134) — per-feature wall source for NeoArachne.
// Top-level enum (the CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS macro can't handle nested
// namespaces). The NeoArachne:: namespace aliases this as `WallSource` internally.
//   Classic           — Classic onion-shell offset, constant width.
//   ArachneStock      — Arachne stock (Cura) variable-width beading.
//   ArachneNeotkoEdge — Arachne with NeotkoEdgeBeadingStrategy: bead 0 and bead n-1
//                       pinned to optimal_width, residual on interior beads only,
//                       hysteresis in getOptimalBeadCount.
//   Off               — No wall emission at this slot (legal only for gap_fill; the
//                       validator in ConfigManipulation blocks outer=Off).
enum class NeoArachneWallSource
{
    Classic,
    ArachneStock,
    ArachneNeotkoEdge,
    Off,
    // NEOTKO_NEOSTROKE_TAG C1 (s325) — NeoStroke: interior planificado POR TRAZOS (esqueleto de la
    // isla, k líneas por trazo, ancho continuo). Sólo legal como inner_walls, con outer Classic.
    NeoStroke
};

// BBS
enum OverhangFanThreshold {
    Overhang_threshold_none = 0,
    Overhang_threshold_1_4,
    Overhang_threshold_2_4,
    Overhang_threshold_3_4,
    Overhang_threshold_4_4,
    Overhang_threshold_bridge
};

// BBS
enum BedType {
    btDefault = 0,
    btPC,
    btEP,
    btPEI,
    btPTE,
    btPCT,
    btGESP,
    btSuperTack,
    btCount
};

// BBS
enum LayerSeq {
    flsAuto, 
    flsCustomize
};

// BBS
enum NozzleType {
    ntUndefine = 0,
    ntHardenedSteel,
    ntStainlessSteel,
    ntBrass,
    ntCount
};

static std::unordered_map<NozzleType, std::string>NozzleTypeEumnToStr = {
    {NozzleType::ntUndefine,        "undefine"},
    {NozzleType::ntHardenedSteel,   "hardened_steel"},
    {NozzleType::ntStainlessSteel,  "stainless_steel"},
    {NozzleType::ntBrass,           "brass"}
};

static std::unordered_map<std::string, NozzleType>NozzleTypeStrToEumn = {
    {"undefine", NozzleType::ntUndefine},
    {"hardened_steel", NozzleType::ntHardenedSteel},
    {"stainless_steel", NozzleType::ntStainlessSteel},
    {"brass", NozzleType::ntBrass}
};

// BBS
enum PrinterStructure {
    psUndefine=0,
    psCoreXY,
    psI3,
    psHbot,
    psDelta
};

// BBS
enum ZHopType {
    zhtAuto = 0,
    zhtNormal,
    zhtSlope,
    zhtSpiral,
    zhtCount
};

enum FilamentMapMode {
    fmmAutoForFlush,
    fmmAutoForMatch,
    fmmManual,
    fmmDefault
};

enum NozzleVolumeType {
    nvtNormal = 0,
    nvtBigTraffic,
    nvtMaxNozzleVolumeType = nvtBigTraffic
};

enum RetractLiftEnforceType {
    rletAllSurfaces = 0,
    rletTopOnly,
    rletBottomOnly,
    rletTopAndBottom
};

// Snapmaker: flow-variant (standard / high flow) presets ------------------------------------------
enum class ConfigFlowDomain {
    Filament,   // *_flow_support key: filament_flow_support
    Process,    // *_flow_support key: process_flow_support
    Printer     // *_flow_support key: printer_flow_support
};

constexpr const char* FLOW_MODE_STANDARD  = "standard";
constexpr const char* FLOW_MODE_HIGH_FLOW = "high_flow";

enum FilamentVolumeType {
    fvtStandard = 0,
    fvtHighFlow = 1,
};

constexpr const char* FILAMENT_GROUPING_STANDARD = "standard";
constexpr const char* FILAMENT_GROUPING_CUSTOM   = "custom";

// Bounds-checked: values outside the mapping render as FLOW_MODE_STANDARD.
const char* to_string(FilamentVolumeType type);

// Unknown names resolve to fvtStandard.
FilamentVolumeType filament_volume_type_from_string(const std::string &str);

size_t flow_variant_index(const std::vector<std::string> &flow_support, const std::string &mode);

const char* flow_support_key(ConfigFlowDomain domain);

// Filament options whose vector values are stored per declared flow variant.
const std::vector<std::string>& filament_flow_variant_options();
bool is_filament_flow_variant_option(const std::string &key);

// Process / printer options whose vector values are stored per declared flow variant.
const std::vector<std::string>& process_flow_variant_options();
bool is_process_flow_variant_option(const std::string &key);

// Machine / print options whose vector values are stored per declared flow variant.
const std::vector<std::string>& machine_flow_variant_options();
bool is_machine_flow_variant_option(const std::string &key);

size_t get_config_idx(const ConfigBase &config, ConfigFlowDomain domain, unsigned int filament_id = 0);

template<typename VectorOption>
inline auto get_value_at(const ConfigBase &config, const VectorOption &opt, ConfigFlowDomain domain, unsigned int filament_id = 0)
    -> decltype(opt.get_at(0))
{
    return opt.get_at(get_config_idx(config, domain, filament_id));
}

// end Snapmaker: flow variant------------------------------------------------------------------------

enum class GCodeThumbnailsFormat {
    PNG, JPG, QOI, BTT_TFT, ColPic
};

enum CounterboreHoleBridgingOption {
    chbNone, chbBridges, chbFilled
};

 enum WipeTowerWallType {
     wtwRectangle = 0,
     wtwCone,
     wtwRib
 };

// NEOTKO_NEOTOWER_TAG_START — tower type selector (decisión s103: enum estilo
// wall_type, default Classic; sandwich/multipass still auto-promotes via
// neotko_forces_tower regardless of this setting).
enum NeoTowerType {
    nttClassic = 0,
    nttNeoTower,
    nttPrivate      // optional private tower type; never selectable in the public build
};
// NEOTKO_NEOTOWER_TAG_END

// NEOTKO — optional private extensions (folder not distributed, see the top-level
// CMakeLists.txt). With them the header below fills these plugs; without them they are empty.
#ifdef NEOTKO_PRIVATE_TOWER
#include "neotko_private/PrivateConfig.hpp"
#else
#define NEOTKO_PRIVATE_PRINT_CONFIG_OPTIONS
#define NEOTKO_PRIVATE_REGION_CONFIG_OPTIONS
#define NEOTKO_PRIVATE_TOWER_TYPE_KEY
#define NEOTKO_PRIVATE_PRESET_KEYS
#define NEOTKO_PRIVATE_TOWER_INVALIDATES(opt_key)
#define NEOTKO_PRIVATE_TOWER_TAB_LINES(optgroup)
#define NEOTKO_PRIVATE_TOWER_TOGGLE_LINES(config, is_private)
#define NEOTKO_PRIVATE_SPECIAL_MODE_TAB_LINES(optgroup)
#define NEOTKO_PRIVATE_SPECIAL_MODE_TOGGLE_LINES(config)
#define NEOTKO_PRIVATE_SPECIAL_MODE_ON(cfg) false
#define NEOTKO_PRIVATE_GCODE_MEMBERS
#define NEOTKO_PRIVATE_EMIT_PERIMETERS(perimeters, gcode) false
#define NEOTKO_PRIVATE_VALIDATE_PRINT
#define NEOTKO_PRIVATE_WALLS_TAB_LINES(optgroup)
#endif

static std::string bed_type_to_gcode_string(const BedType type)
{
    std::string type_str;

    switch (type) {
    case btSuperTack:
        type_str = "supertack_plate";
        break;
    case btPC:
        type_str = "cool_plate";
        break;
    case btPCT:
        type_str = "textured_cool_plate";
        break;
    case btEP:
        type_str = "eng_plate";
        break;
    case btPEI:
        type_str = "hot_plate";
        break;
    case btPTE:
        type_str = "textured_plate";
        break;
    default:
        type_str = "unknown";
        break;
    }

    return type_str;
}

static std::string get_bed_temp_key(const BedType type)
{
    if (type == btSuperTack)
        return "supertack_plate_temp";

    if (type == btPC)
        return "cool_plate_temp";

    if (type == btPCT)
        return "textured_cool_plate_temp";

    if (type == btEP)
        return "eng_plate_temp";

    if (type == btPEI)
        return "hot_plate_temp";

    if (type == btPTE)
        return "textured_plate_temp";

    if (type == btGESP)
        return "graphic_effect_plate_temp";

    return "";
}

static std::string get_bed_temp_1st_layer_key(const BedType type)
{
    if (type == btSuperTack)
        return "supertack_plate_temp_initial_layer";

    if (type == btPC)
        return "cool_plate_temp_initial_layer";

    if (type == btPCT)
        return "textured_cool_plate_temp_initial_layer";

    if (type == btEP)
        return "eng_plate_temp_initial_layer";

    if (type == btPEI)
        return "hot_plate_temp_initial_layer";

    if (type == btPTE)
        return "textured_plate_temp_initial_layer";

    if (type == btGESP)
        return "graphic_effect_plate_temp_initial_layer";

    return "";
}

#define CONFIG_OPTION_ENUM_DECLARE_STATIC_MAPS(NAME) \
    template<> const t_config_enum_names& ConfigOptionEnum<NAME>::get_enum_names(); \
    template<> const t_config_enum_values& ConfigOptionEnum<NAME>::get_enum_values();

CONFIG_OPTION_ENUM_DECLARE_STATIC_MAPS(PrinterTechnology)
CONFIG_OPTION_ENUM_DECLARE_STATIC_MAPS(GCodeFlavor)
CONFIG_OPTION_ENUM_DECLARE_STATIC_MAPS(FuzzySkinType)
CONFIG_OPTION_ENUM_DECLARE_STATIC_MAPS(FuzzySkinMode)
CONFIG_OPTION_ENUM_DECLARE_STATIC_MAPS(NoiseType)
CONFIG_OPTION_ENUM_DECLARE_STATIC_MAPS(TextureBumpType)
CONFIG_OPTION_ENUM_DECLARE_STATIC_MAPS(TextureProjectionMode)
CONFIG_OPTION_ENUM_DECLARE_STATIC_MAPS(TextureProjectionAxis)
CONFIG_OPTION_ENUM_DECLARE_STATIC_MAPS(NeoStitchTarget)
CONFIG_OPTION_ENUM_DECLARE_STATIC_MAPS(InfillPattern)
CONFIG_OPTION_ENUM_DECLARE_STATIC_MAPS(IroningType)
CONFIG_OPTION_ENUM_DECLARE_STATIC_MAPS(SlicingMode)
CONFIG_OPTION_ENUM_DECLARE_STATIC_MAPS(SupportMaterialPattern)
CONFIG_OPTION_ENUM_DECLARE_STATIC_MAPS(SupportMaterialStyle)
CONFIG_OPTION_ENUM_DECLARE_STATIC_MAPS(SupportMaterialInterfacePattern)
CONFIG_OPTION_ENUM_DECLARE_STATIC_MAPS(SupportMaterialWaveRoofPattern) // NEOTKO_WAVESUPPORT_TAG_VARIANTS
CONFIG_OPTION_ENUM_DECLARE_STATIC_MAPS(SupportMaterialWaveRoofOrder)   // NEOTKO_WAVESUPPORT_TAG_VARIANTS
// BBS
CONFIG_OPTION_ENUM_DECLARE_STATIC_MAPS(SupportType)
CONFIG_OPTION_ENUM_DECLARE_STATIC_MAPS(SeamPosition)
CONFIG_OPTION_ENUM_DECLARE_STATIC_MAPS(SeamScarfType)
CONFIG_OPTION_ENUM_DECLARE_STATIC_MAPS(SLADisplayOrientation)
CONFIG_OPTION_ENUM_DECLARE_STATIC_MAPS(SLAPillarConnectionMode)
CONFIG_OPTION_ENUM_DECLARE_STATIC_MAPS(BrimType)
CONFIG_OPTION_ENUM_DECLARE_STATIC_MAPS(TimelapseType)
CONFIG_OPTION_ENUM_DECLARE_STATIC_MAPS(BedType)
CONFIG_OPTION_ENUM_DECLARE_STATIC_MAPS(SkirtType)
CONFIG_OPTION_ENUM_DECLARE_STATIC_MAPS(DraftShield)
CONFIG_OPTION_ENUM_DECLARE_STATIC_MAPS(ForwardCompatibilitySubstitutionRule)
CONFIG_OPTION_ENUM_DECLARE_STATIC_MAPS(GCodeThumbnailsFormat)
CONFIG_OPTION_ENUM_DECLARE_STATIC_MAPS(CounterboreHoleBridgingOption)
CONFIG_OPTION_ENUM_DECLARE_STATIC_MAPS(PrintHostType)
CONFIG_OPTION_ENUM_DECLARE_STATIC_MAPS(AuthorizationType)
CONFIG_OPTION_ENUM_DECLARE_STATIC_MAPS(WipeTowerWallType)
CONFIG_OPTION_ENUM_DECLARE_STATIC_MAPS(NeoTowerType) // NEOTKO_NEOTOWER_TAG s104
CONFIG_OPTION_ENUM_DECLARE_STATIC_MAPS(PerimeterGeneratorType)
// Snapmaker: flow-variant
CONFIG_OPTION_ENUM_DECLARE_STATIC_MAPS(FilamentVolumeType)

#undef CONFIG_OPTION_ENUM_DECLARE_STATIC_MAPS

class DynamicPrintConfig;

// Defines each and every confiuration option of Slic3r, including the properties of the GUI dialogs.
// Does not store the actual values, but defines default values.
class PrintConfigDef : public ConfigDef
{
public:
    PrintConfigDef();

    static void handle_legacy(t_config_option_key &opt_key, std::string &value);
    static void handle_legacy_composite(DynamicPrintConfig &config);

    // Array options growing with the number of extruders
    const std::vector<std::string>& extruder_option_keys() const { return m_extruder_option_keys; }
    // Options defining the extruder retract properties. These keys are sorted lexicographically.
    // The extruder retract keys could be overidden by the same values defined at the Filament level
    // (then the key is further prefixed with the "filament_" prefix).
    const std::vector<std::string>& extruder_retract_keys() const { return m_extruder_retract_keys; }

    // BBS
    const std::vector<std::string>& filament_option_keys() const { return m_filament_option_keys; }
    const std::vector<std::string>& filament_retract_keys() const { return m_filament_retract_keys; }

private:
    void init_common_params();
    void init_fff_params();
    void init_extruder_option_keys();
    void init_sla_params();

    std::vector<std::string>    m_extruder_option_keys;
    std::vector<std::string>    m_extruder_retract_keys;

    // BBS
    void init_filament_option_keys();

    std::vector<std::string>    m_filament_option_keys;
    std::vector<std::string>    m_filament_retract_keys;
};

// The one and only global definition of SLic3r configuration options.
// This definition is constant.
extern const PrintConfigDef print_config_def;

class StaticPrintConfig;

// Minimum object distance for arrangement, based on printer technology.
double min_object_distance(const ConfigBase &cfg);

// Slic3r dynamic configuration, used to override the configuration
// per object, per modification volume or per printing material.
// The dynamic configuration is also used to store user modifications of the print global parameters,
// so the modified configuration values may be diffed against the active configuration
// to invalidate the proper slicing resp. g-code generation processing steps.
// This object is mapped to Perl as Slic3r::Config.
class DynamicPrintConfig : public DynamicConfig
{
public:
    DynamicPrintConfig() {}
    DynamicPrintConfig(const DynamicPrintConfig &rhs) : DynamicConfig(rhs) {}
    DynamicPrintConfig(DynamicPrintConfig &&rhs) noexcept : DynamicConfig(std::move(rhs)) {}
    explicit DynamicPrintConfig(const StaticPrintConfig &rhs);
    explicit DynamicPrintConfig(const ConfigBase &rhs) : DynamicConfig(rhs) {}

    DynamicPrintConfig& operator=(const DynamicPrintConfig &rhs) { DynamicConfig::operator=(rhs); return *this; }
    DynamicPrintConfig& operator=(DynamicPrintConfig &&rhs) noexcept { DynamicConfig::operator=(std::move(rhs)); return *this; }

    static DynamicPrintConfig  full_print_config();
    static DynamicPrintConfig* new_from_defaults_keys(const std::vector<std::string> &keys);

    // Overrides ConfigBase::def(). Static configuration definition. Any value stored into this ConfigBase shall have its definition here.
    const ConfigDef*    def() const override { return &print_config_def; }

    void                normalize_fdm(int used_filaments = 0);
    void                normalize_fdm_1();
    //return the changed param set
    t_config_option_keys normalize_fdm_2(int num_objects, int used_filaments = 0);

    void                set_num_extruders(unsigned int num_extruders);

    // BBS
    void                set_num_filaments(unsigned int num_filaments);

    //BBS
    // Validate the PrintConfig. Returns an empty string on success, otherwise an error message is returned.
    std::map<std::string, std::string>         validate(bool under_cli = false);

    // Verify whether the opt_key has not been obsoleted or renamed.
    // Both opt_key and value may be modified by handle_legacy().
    // If the opt_key is no more valid in this version of Slic3r, opt_key is cleared by handle_legacy().
    // handle_legacy() is called internally by set_deserialize().
    void                handle_legacy(t_config_option_key &opt_key, std::string &value) const override
        { PrintConfigDef::handle_legacy(opt_key, value); }

    // Called after a config is loaded as a whole.
    // Perform composite conversions, for example merging multiple keys into one key.
    // For conversion of single options, the handle_legacy() method above is called.
    void                handle_legacy_composite() override
        { PrintConfigDef::handle_legacy_composite(*this); }

    //BBS special case Support G/ Support W
    std::string get_filament_type(std::string &displayed_filament_type, int id = 0);

    bool is_custom_defined();
};

void handle_legacy_sla(DynamicPrintConfig &config);

class StaticPrintConfig : public StaticConfig
{
public:
    StaticPrintConfig() {}

    // Overrides ConfigBase::def(). Static configuration definition. Any value stored into this ConfigBase shall have its definition here.
    const ConfigDef*    def() const override { return &print_config_def; }
    // Reference to the cached list of keys.
    virtual const t_config_option_keys& keys_ref() const = 0;

protected:
    // Verify whether the opt_key has not been obsoleted or renamed.
    // Both opt_key and value may be modified by handle_legacy().
    // If the opt_key is no more valid in this version of Slic3r, opt_key is cleared by handle_legacy().
    // handle_legacy() is called internally by set_deserialize().
    void                handle_legacy(t_config_option_key &opt_key, std::string &value) const override
        { PrintConfigDef::handle_legacy(opt_key, value); }

    // Internal class for keeping a dynamic map to static options.
    class StaticCacheBase
    {
    public:
        // To be called during the StaticCache setup.
        // Add one ConfigOption into m_map_name_to_offset.
        template<typename T>
        void                opt_add(const std::string &name, const char *base_ptr, const T &opt)
        {
            assert(m_map_name_to_offset.find(name) == m_map_name_to_offset.end());
            m_map_name_to_offset[name] = (const char*)&opt - base_ptr;
        }

    protected:
        std::map<std::string, ptrdiff_t>    m_map_name_to_offset;
    };

    // Parametrized by the type of the topmost class owning the options.
    template<typename T>
    class StaticCache : public StaticCacheBase
    {
    public:
        // Calling the constructor of m_defaults with 0 forces m_defaults to not run the initialization.
        StaticCache() : m_defaults(nullptr) {}
        ~StaticCache() { delete m_defaults; m_defaults = nullptr; }

        bool                initialized() const { return ! m_keys.empty(); }

        ConfigOption*       optptr(const std::string &name, T *owner) const
        {
            const auto it = m_map_name_to_offset.find(name);
            return (it == m_map_name_to_offset.end()) ? nullptr : reinterpret_cast<ConfigOption*>((char*)owner + it->second);
        }

        const ConfigOption* optptr(const std::string &name, const T *owner) const
        {
            const auto it = m_map_name_to_offset.find(name);
            return (it == m_map_name_to_offset.end()) ? nullptr : reinterpret_cast<const ConfigOption*>((const char*)owner + it->second);
        }

        const std::vector<std::string>& keys()      const { return m_keys; }
        const T&                        defaults()  const { return *m_defaults; }

        // To be called during the StaticCache setup.
        // Collect option keys from m_map_name_to_offset,
        // assign default values to m_defaults.
        void                finalize(T *defaults, const ConfigDef *defs)
        {
            assert(defs != nullptr);
            m_defaults = defaults;
            m_keys.clear();
            m_keys.reserve(m_map_name_to_offset.size());
            for (const auto &kvp : defs->options) {
                // Find the option given the option name kvp.first by an offset from (char*)m_defaults.
                ConfigOption *opt = this->optptr(kvp.first, m_defaults);
                if (opt == nullptr)
                    // This option is not defined by the ConfigBase of type T.
                    continue;
                m_keys.emplace_back(kvp.first);
                const ConfigOptionDef *def = defs->get(kvp.first);
                assert(def != nullptr);
                if (def->default_value)
                    opt->set(def->default_value.get());
            }
        }

    private:
        T                                  *m_defaults;
        std::vector<std::string>            m_keys;
    };
};

#define STATIC_PRINT_CONFIG_CACHE_BASE(CLASS_NAME) \
public: \
    /* Overrides ConfigBase::optptr(). Find ando/or create a ConfigOption instance for a given name. */ \
    const ConfigOption*      optptr(const t_config_option_key &opt_key) const override \
        { return s_cache_##CLASS_NAME.optptr(opt_key, this); } \
    /* Overrides ConfigBase::optptr(). Find ando/or create a ConfigOption instance for a given name. */ \
    ConfigOption*            optptr(const t_config_option_key &opt_key, bool create = false) override \
        { return s_cache_##CLASS_NAME.optptr(opt_key, this); } \
    /* Overrides ConfigBase::keys(). Collect names of all configuration values maintained by this configuration store. */ \
    t_config_option_keys     keys() const override { return s_cache_##CLASS_NAME.keys(); } \
    const t_config_option_keys& keys_ref() const override { return s_cache_##CLASS_NAME.keys(); } \
    static const CLASS_NAME& defaults() { assert(s_cache_##CLASS_NAME.initialized()); return s_cache_##CLASS_NAME.defaults(); } \
private: \
    friend int print_config_static_initializer(); \
    static void initialize_cache() \
    { \
        assert(! s_cache_##CLASS_NAME.initialized()); \
        if (! s_cache_##CLASS_NAME.initialized()) { \
            CLASS_NAME *inst = new CLASS_NAME(1); \
            inst->initialize(s_cache_##CLASS_NAME, (const char*)inst); \
            s_cache_##CLASS_NAME.finalize(inst, inst->def()); \
        } \
    } \
    /* Cache object holding a key/option map, a list of option keys and a copy of this static config initialized with the defaults. */ \
    static StaticPrintConfig::StaticCache<CLASS_NAME> s_cache_##CLASS_NAME;

#define STATIC_PRINT_CONFIG_CACHE(CLASS_NAME) \
    STATIC_PRINT_CONFIG_CACHE_BASE(CLASS_NAME) \
public: \
    /* Public default constructor will initialize the key/option cache and the default object copy if needed. */ \
    CLASS_NAME() { assert(s_cache_##CLASS_NAME.initialized()); *this = s_cache_##CLASS_NAME.defaults(); } \
protected: \
    /* Protected constructor to be called when compounded. */ \
    CLASS_NAME(int) {}

#define STATIC_PRINT_CONFIG_CACHE_DERIVED(CLASS_NAME) \
    STATIC_PRINT_CONFIG_CACHE_BASE(CLASS_NAME) \
public: \
    /* Overrides ConfigBase::def(). Static configuration definition. Any value stored into this ConfigBase shall have its definition here. */ \
    const ConfigDef*    def() const override { return &print_config_def; } \
    /* Handle legacy and obsoleted config keys */ \
    void                handle_legacy(t_config_option_key &opt_key, std::string &value) const override \
        { PrintConfigDef::handle_legacy(opt_key, value); }

#define PRINT_CONFIG_CLASS_ELEMENT_DEFINITION(r, data, elem) BOOST_PP_TUPLE_ELEM(0, elem) BOOST_PP_TUPLE_ELEM(1, elem);
#define PRINT_CONFIG_CLASS_ELEMENT_INITIALIZATION2(KEY) cache.opt_add(BOOST_PP_STRINGIZE(KEY), base_ptr, this->KEY);
#define PRINT_CONFIG_CLASS_ELEMENT_INITIALIZATION(r, data, elem) PRINT_CONFIG_CLASS_ELEMENT_INITIALIZATION2(BOOST_PP_TUPLE_ELEM(1, elem))
#define PRINT_CONFIG_CLASS_ELEMENT_HASH(r, data, elem) boost::hash_combine(seed, BOOST_PP_TUPLE_ELEM(1, elem).hash());
#define PRINT_CONFIG_CLASS_ELEMENT_EQUAL(r, data, elem) if (! (BOOST_PP_TUPLE_ELEM(1, elem) == rhs.BOOST_PP_TUPLE_ELEM(1, elem))) return false;
#define PRINT_CONFIG_CLASS_ELEMENT_LOWER(r, data, elem) \
        if (BOOST_PP_TUPLE_ELEM(1, elem) < rhs.BOOST_PP_TUPLE_ELEM(1, elem)) return true; \
        if (! (BOOST_PP_TUPLE_ELEM(1, elem) == rhs.BOOST_PP_TUPLE_ELEM(1, elem))) return false;

#define PRINT_CONFIG_CLASS_DEFINE(CLASS_NAME, PARAMETER_DEFINITION_SEQ) \
class CLASS_NAME : public StaticPrintConfig { \
    STATIC_PRINT_CONFIG_CACHE(CLASS_NAME) \
public: \
    BOOST_PP_SEQ_FOR_EACH(PRINT_CONFIG_CLASS_ELEMENT_DEFINITION, _, PARAMETER_DEFINITION_SEQ) \
    size_t hash() const throw() \
    { \
        size_t seed = 0; \
        BOOST_PP_SEQ_FOR_EACH(PRINT_CONFIG_CLASS_ELEMENT_HASH, _, PARAMETER_DEFINITION_SEQ) \
        return seed; \
    } \
    bool operator==(const CLASS_NAME &rhs) const throw() \
    { \
        BOOST_PP_SEQ_FOR_EACH(PRINT_CONFIG_CLASS_ELEMENT_EQUAL, _, PARAMETER_DEFINITION_SEQ) \
        return true; \
    } \
    bool operator!=(const CLASS_NAME &rhs) const throw() { return ! (*this == rhs); } \
    bool operator<(const CLASS_NAME &rhs) const throw() \
    { \
        BOOST_PP_SEQ_FOR_EACH(PRINT_CONFIG_CLASS_ELEMENT_LOWER, _, PARAMETER_DEFINITION_SEQ) \
        return false; \
    } \
protected: \
    void initialize(StaticCacheBase &cache, const char *base_ptr) \
    { \
        BOOST_PP_SEQ_FOR_EACH(PRINT_CONFIG_CLASS_ELEMENT_INITIALIZATION, _, PARAMETER_DEFINITION_SEQ) \
    } \
};

#define PRINT_CONFIG_CLASS_DERIVED_CLASS_LIST_ITEM(r, data, i, elem) BOOST_PP_COMMA_IF(i) public elem
#define PRINT_CONFIG_CLASS_DERIVED_CLASS_LIST(CLASSES_PARENTS_TUPLE) BOOST_PP_SEQ_FOR_EACH_I(PRINT_CONFIG_CLASS_DERIVED_CLASS_LIST_ITEM, _, BOOST_PP_TUPLE_TO_SEQ(CLASSES_PARENTS_TUPLE))
#define PRINT_CONFIG_CLASS_DERIVED_INITIALIZER_ITEM(r, VALUE, i, elem) BOOST_PP_COMMA_IF(i) elem(VALUE)
#define PRINT_CONFIG_CLASS_DERIVED_INITIALIZER(CLASSES_PARENTS_TUPLE, VALUE) BOOST_PP_SEQ_FOR_EACH_I(PRINT_CONFIG_CLASS_DERIVED_INITIALIZER_ITEM, VALUE, BOOST_PP_TUPLE_TO_SEQ(CLASSES_PARENTS_TUPLE))
#define PRINT_CONFIG_CLASS_DERIVED_INITCACHE_ITEM(r, data, elem) this->elem::initialize(cache, base_ptr);
#define PRINT_CONFIG_CLASS_DERIVED_INITCACHE(CLASSES_PARENTS_TUPLE) BOOST_PP_SEQ_FOR_EACH(PRINT_CONFIG_CLASS_DERIVED_INITCACHE_ITEM, _, BOOST_PP_TUPLE_TO_SEQ(CLASSES_PARENTS_TUPLE))
#define PRINT_CONFIG_CLASS_DERIVED_HASH(r, data, elem) boost::hash_combine(seed, static_cast<const elem*>(this)->hash());
#define PRINT_CONFIG_CLASS_DERIVED_EQUAL(r, data, elem) \
    if (! (*static_cast<const elem*>(this) == static_cast<const elem&>(rhs))) return false;

// Generic version, with or without new parameters. Don't use this directly.
#define PRINT_CONFIG_CLASS_DERIVED_DEFINE1(CLASS_NAME, CLASSES_PARENTS_TUPLE, PARAMETER_DEFINITION, PARAMETER_REGISTRATION, PARAMETER_HASHES, PARAMETER_EQUALS) \
class CLASS_NAME : PRINT_CONFIG_CLASS_DERIVED_CLASS_LIST(CLASSES_PARENTS_TUPLE) { \
    STATIC_PRINT_CONFIG_CACHE_DERIVED(CLASS_NAME) \
    CLASS_NAME() : PRINT_CONFIG_CLASS_DERIVED_INITIALIZER(CLASSES_PARENTS_TUPLE, 0) { assert(s_cache_##CLASS_NAME.initialized()); *this = s_cache_##CLASS_NAME.defaults(); } \
public: \
    PARAMETER_DEFINITION \
    size_t hash() const throw() \
    { \
        size_t seed = 0; \
        BOOST_PP_SEQ_FOR_EACH(PRINT_CONFIG_CLASS_DERIVED_HASH, _, BOOST_PP_TUPLE_TO_SEQ(CLASSES_PARENTS_TUPLE)) \
        PARAMETER_HASHES \
        return seed; \
    } \
    bool operator==(const CLASS_NAME &rhs) const throw() \
    { \
        BOOST_PP_SEQ_FOR_EACH(PRINT_CONFIG_CLASS_DERIVED_EQUAL, _, BOOST_PP_TUPLE_TO_SEQ(CLASSES_PARENTS_TUPLE)) \
        PARAMETER_EQUALS \
        return true; \
    } \
    bool operator!=(const CLASS_NAME &rhs) const throw() { return ! (*this == rhs); } \
protected: \
    CLASS_NAME(int) : PRINT_CONFIG_CLASS_DERIVED_INITIALIZER(CLASSES_PARENTS_TUPLE, 1) {} \
    void initialize(StaticCacheBase &cache, const char* base_ptr) { \
        PRINT_CONFIG_CLASS_DERIVED_INITCACHE(CLASSES_PARENTS_TUPLE) \
        PARAMETER_REGISTRATION \
    } \
};
// Variant without adding new parameters.
#define PRINT_CONFIG_CLASS_DERIVED_DEFINE0(CLASS_NAME, CLASSES_PARENTS_TUPLE) \
    PRINT_CONFIG_CLASS_DERIVED_DEFINE1(CLASS_NAME, CLASSES_PARENTS_TUPLE, BOOST_PP_EMPTY(), BOOST_PP_EMPTY(), BOOST_PP_EMPTY(), BOOST_PP_EMPTY())
// Variant with adding new parameters.
#define PRINT_CONFIG_CLASS_DERIVED_DEFINE(CLASS_NAME, CLASSES_PARENTS_TUPLE, PARAMETER_DEFINITION_SEQ) \
    PRINT_CONFIG_CLASS_DERIVED_DEFINE1(CLASS_NAME, CLASSES_PARENTS_TUPLE, \
        BOOST_PP_SEQ_FOR_EACH(PRINT_CONFIG_CLASS_ELEMENT_DEFINITION, _, PARAMETER_DEFINITION_SEQ), \
        BOOST_PP_SEQ_FOR_EACH(PRINT_CONFIG_CLASS_ELEMENT_INITIALIZATION, _, PARAMETER_DEFINITION_SEQ), \
        BOOST_PP_SEQ_FOR_EACH(PRINT_CONFIG_CLASS_ELEMENT_HASH, _, PARAMETER_DEFINITION_SEQ), \
        BOOST_PP_SEQ_FOR_EACH(PRINT_CONFIG_CLASS_ELEMENT_EQUAL, _, PARAMETER_DEFINITION_SEQ))

// This object is mapped to Perl as Slic3r::Config::PrintObject.
PRINT_CONFIG_CLASS_DEFINE(
    PrintObjectConfig,

    ((ConfigOptionFloat,               brim_object_gap))
    ((ConfigOptionEnum<BrimType>,      brim_type))
    ((ConfigOptionFloat,               brim_width))
    ((ConfigOptionFloat,               brim_ears_detection_length))
    ((ConfigOptionFloat,               brim_ears_max_angle))
    ((ConfigOptionFloat,               skirt_start_angle))
    ((ConfigOptionBool,                bridge_no_support))
    ((ConfigOptionFloat,               elefant_foot_compensation))
    ((ConfigOptionInt,                 elefant_foot_compensation_layers))
    ((ConfigOptionFloat,               max_bridge_length))
    ((ConfigOptionFloatOrPercent,      line_width))
    // Force the generation of solid shells between adjacent materials/volumes.
    ((ConfigOptionBool,                interface_shells))
    ((ConfigOptionFloat,               layer_height))
    ((ConfigOptionFloat,               mmu_segmented_region_max_width))
    ((ConfigOptionFloat,               mmu_segmented_region_interlocking_depth))
    // NEOTKO_PAINTERPRO_TAG — Painter Pro Mode "extra walls": adds this many perimeter
    // walls to painted regions only. Consumed in PrintApply.cpp's generate_print_object_regions().
    ((ConfigOptionInt,                 mmu_segmented_region_extra_walls))
    ((ConfigOptionInt,                 mmu_segmented_region_surface_depth))
    // NEOTKO_PAINTERPRO_TAG — per-color overrides, indexed by 1-based paint slot id (entry 0
    // unused). Entry 0/absent = fall back to the scalar (global) key above.
    ((ConfigOptionInts,                mmu_segmented_region_extra_walls_per_color))
    ((ConfigOptionInts,                mmu_segmented_region_surface_depth_per_color))
    ((ConfigOptionInts,                mmu_segmented_region_bottom_depth_per_color))   // NEOTKO_PAINTERPRO_TAG 2_51
    ((ConfigOptionFloat,               raft_contact_distance))
    ((ConfigOptionFloat,               raft_expansion))
    ((ConfigOptionPercent,             raft_first_layer_density))
    ((ConfigOptionFloat,               raft_first_layer_expansion))
    ((ConfigOptionInt,                 raft_layers))
    ((ConfigOptionEnum<SeamPosition>,  seam_position))
    ((ConfigOptionBool,                staggered_inner_seams))
    ((ConfigOptionFloat,               slice_closing_radius))
    ((ConfigOptionEnum<SlicingMode>,   slicing_mode))
    ((ConfigOptionBool,                enable_support))
    // Automatic supports (generated based on support_threshold_angle).
    ((ConfigOptionEnum<SupportType>,   support_type))
    // Direction of the support pattern (in XY plane).`
    ((ConfigOptionFloat,               support_angle))
    ((ConfigOptionBool,                support_on_build_plate_only))
    ((ConfigOptionBool,                support_critical_regions_only))
    ((ConfigOptionBool,                support_remove_small_overhang))
    ((ConfigOptionFloat,               support_top_z_distance))
    ((ConfigOptionFloat,               support_bottom_z_distance))
    ((ConfigOptionInt,                 enforce_support_layers))
    ((ConfigOptionInt,                 support_filament))
    ((ConfigOptionFloatOrPercent,      support_line_width))
    ((ConfigOptionBool,                support_interface_not_for_body))
    ((ConfigOptionBool,                support_interface_loop_pattern))
    ((ConfigOptionInt,                 support_interface_filament))
    ((ConfigOptionInt,                 support_interface_top_layers))
    ((ConfigOptionInt,                 support_interface_bottom_layers))
    // Spacing between interface lines (the hatching distance). Set zero to get a solid interface.
    ((ConfigOptionFloat,               support_interface_spacing))
    ((ConfigOptionFloat,                support_interface_min_area))   // Upstream Snapmaker 2.4.2
    ((ConfigOptionFloats,              support_interface_speed))
    ((ConfigOptionEnum<SupportMaterialPattern>, support_base_pattern))
    ((ConfigOptionEnum<SupportMaterialInterfacePattern>, support_interface_pattern))
    // NEOTKO_WAVESUPPORT_TAG_VARIANTS — Fase 4d: Wave roof SHAPE (Concentric/Wave) + print ORDER
    // (Smart/ZigZag/Monotonic) + reverse toggle. Only honoured when SupportType::stWaveSupport +
    // support_interface_pattern == smipWave.
    ((ConfigOptionEnum<SupportMaterialWaveRoofPattern>, wavesupport_roof_pattern))
    ((ConfigOptionEnum<SupportMaterialWaveRoofOrder>,   wavesupport_roof_order))
    ((ConfigOptionBool,                wavesupport_roof_reverse))
    // Hollow pillar: N concentric perimeters, no infill (0 = solid, current behaviour).
    ((ConfigOptionInt,                 wavesupport_wall_loops))
    // NEOTKO_NEOWEAVE_CONTACT_TAG — WAVESUPPORT_PLAN.md Fase 5 (Mecanismo 2): neoweave the object's
    // first layer that rests on a support roof — a Z oscillation applied at GCode time to whatever
    // already prints there (colour/pattern untouched), to create contact microgaps → easier support
    // removal. Independent of Sandwich painting. On/off + wave params, shown in Support settings.
    ((ConfigOptionBool,                support_neoweave_enabled))
    ((ConfigOptionFloat,               support_neoweave_amplitude))
    ((ConfigOptionFloat,               support_neoweave_period))
    // Spacing between support material lines (the hatching distance).
    ((ConfigOptionFloat,               support_base_pattern_spacing))
    ((ConfigOptionFloat,               support_expansion))
    ((ConfigOptionFloats,              support_speed))
    ((ConfigOptionEnum<SupportMaterialStyle>, support_style))
    // BBS
    //((ConfigOptionBool,                independent_support_layer_height))
    // Orca internal thick bridge
    ((ConfigOptionBool,                thick_bridges))
    ((ConfigOptionBool,                thick_internal_bridges))
    ((ConfigOptionEnum<InternalBridgeFilter>,  dont_filter_internal_bridges))
    // Orca
    ((ConfigOptionEnum<EnableExtraBridgeLayer>,  enable_extra_bridge_layer))
    ((ConfigOptionPercent,              internal_bridge_density))
    // Overhang angle threshold.
    ((ConfigOptionInt,                 support_threshold_angle))
    ((ConfigOptionFloatOrPercent,      support_threshold_overlap))
    ((ConfigOptionFloat,               support_object_xy_distance))
    ((ConfigOptionFloat,               support_object_first_layer_gap))
    // NEOTKO_XOBJ_TAG s225 — cross-object support avoidance (A1): tree support of this
    // object treats every OTHER object's instances on the plate as collision geometry.
    ((ConfigOptionBool,                support_cross_object_avoidance))
    ((ConfigOptionBool,                support_ironing))
    ((ConfigOptionEnum<InfillPattern>, support_ironing_pattern))
    ((ConfigOptionPercent,             support_ironing_flow))
    ((ConfigOptionFloat,               support_ironing_spacing))
    ((ConfigOptionFloat,               xy_hole_compensation))
    ((ConfigOptionFloat,               xy_contour_compensation))
    ((ConfigOptionBool,                flush_into_objects))
    // BBS
    ((ConfigOptionBool,                flush_into_infill))
    ((ConfigOptionBool,                flush_into_support))
    // BBS
    ((ConfigOptionFloat,              tree_support_branch_distance))
    ((ConfigOptionFloat,              tree_support_tip_diameter))
    ((ConfigOptionFloat,              tree_support_branch_diameter))
    ((ConfigOptionFloat,              tree_support_branch_angle))
    ((ConfigOptionFloat,              tree_support_branch_diameter_angle))
    ((ConfigOptionFloat,              tree_support_angle_slow))
    ((ConfigOptionInt,                tree_support_wall_count))
    ((ConfigOptionBool,               tree_support_adaptive_layer_height))
    ((ConfigOptionBool,               tree_support_auto_brim))
    ((ConfigOptionFloat,              tree_support_brim_width))
    ((ConfigOptionBool,               detect_narrow_internal_solid_infill))
    // ((ConfigOptionBool,               adaptive_layer_height))
    ((ConfigOptionFloat,              support_bottom_interface_spacing))
    ((ConfigOptionEnum<PerimeterGeneratorType>, wall_generator))
    ((ConfigOptionPercent,            wall_transition_length))
    ((ConfigOptionPercent,            wall_transition_filter_deviation))
    ((ConfigOptionFloat,              wall_transition_angle))
    ((ConfigOptionInt,                wall_distribution_count))
    ((ConfigOptionPercent,            min_feature_size))
    ((ConfigOptionPercent,            initial_layer_min_bead_width))
    ((ConfigOptionPercent,            min_bead_width))

    // Orca
    ((ConfigOptionFloat,              make_overhang_printable_angle))
    ((ConfigOptionFloat,              make_overhang_printable_hole_size))
    ((ConfigOptionFloat,              tree_support_branch_distance_organic))
    ((ConfigOptionPercent,            tree_support_top_rate))
    ((ConfigOptionFloat,              tree_support_branch_diameter_organic))
    ((ConfigOptionFloat,              tree_support_branch_angle_organic))
    // Snapmaker: Support transition layer parameters (Upstream Snapmaker 2.4.2)
    ((ConfigOptionInt,                tree_support_transition_layers))
    ((ConfigOptionBool,               support_transition_perimeter))
    ((ConfigOptionFloats,             support_transition_speed))
    ((ConfigOptionFloatOrPercent,     support_transition_flow_ratio))
    ((ConfigOptionEnum<GapFillTarget>,gap_fill_target))
    ((ConfigOptionFloat,              min_length_factor))

    // Move all acceleration and jerk settings to object
    ((ConfigOptionFloats,             default_acceleration))
    ((ConfigOptionFloats,             outer_wall_acceleration))
    ((ConfigOptionFloats,             inner_wall_acceleration))
    ((ConfigOptionFloats,             top_surface_acceleration))
    ((ConfigOptionFloats,             initial_layer_acceleration))
    ((ConfigOptionFloatsOrPercents,   bridge_acceleration))
    ((ConfigOptionFloats,             travel_acceleration))
    ((ConfigOptionFloatOrPercent,     first_layer_travel_acceleration))
    ((ConfigOptionFloatsOrPercents,   sparse_infill_acceleration))
    ((ConfigOptionFloatsOrPercents,   internal_solid_infill_acceleration))

    ((ConfigOptionFloats,             default_jerk))
    ((ConfigOptionFloats,             outer_wall_jerk))
    ((ConfigOptionFloats,             inner_wall_jerk))
    ((ConfigOptionFloats,             infill_jerk))
    ((ConfigOptionFloats,             top_surface_jerk))
    ((ConfigOptionFloats,             initial_layer_jerk))
    ((ConfigOptionFloats,             travel_jerk))
    ((ConfigOptionFloatOrPercent,     first_layer_travel_jerk))
    ((ConfigOptionBool,               precise_z_height))
    ((ConfigOptionFloats,             default_junction_deviation))
        
    ((ConfigOptionBool, interlocking_beam))
    ((ConfigOptionFloat,interlocking_beam_width))
    ((ConfigOptionFloat,interlocking_orientation))
    ((ConfigOptionInt,  interlocking_beam_layer_count))
    ((ConfigOptionInt,  interlocking_depth))
    ((ConfigOptionInt,  interlocking_boundary_avoidance))

    // Orca: internal use only
    ((ConfigOptionBool,  calib_flowrate_topinfill_special_order)) // ORCA: special flag for flow rate calibration

    // NEOTKO_MULTIPASS_TAG_START — Penultimate top layers (Sandwich engine, Fase 2)
    ((ConfigOptionEnum<InfillPattern>, penultimate_solid_infill_pattern))
    ((ConfigOptionPercent,  penultimate_solid_infill_density))
    ((ConfigOptionInt,      penultimate_top_layers))
    ((ConfigOptionFloat,    penultimate_infill_speed))
    // NEOTKO_MULTIPASS_TAG_END
    // NeotkoLIBRE — s133: slice-time mirror of the LibreMode active state (app_config
    // "neotko_libre_mode"). Injected at background_process.apply so the engine knows LibreMode
    // is on (e.g. downgrade the empty-first-layer error for intentionally floating objects).
    // Hidden/dev; carries no bridge-infill behaviour.
    ((ConfigOptionBool,     neotko_libre_mode))
    // NEOTKO_GRAVITY_TAG s226 — "True Objects" mode (user-facing name of the Gravity mechanism;
    // docs/FUTURE/GRAVITY_MASTER_PLAN.md). Slice-time mirror of the app_config "neotko_true_objects"
    // toggle. false = stock: the slicer assumes "below me = my own previous layer" and "my layer 0
    // is the bed". true = each object is treated as a real independent body — the real floor is
    // measured against the other objects on the plate, so a face resting on another piece stops
    // being a false bridge and a face hanging in the air stops being false solid.
    ((ConfigOptionBool,     neotko_true_objects))
    // NEOTKO_GRAVITY_TAG s226 — contact tolerance as a FRACTION OF THE LAYER HEIGHT (never mm):
    // the mesh is sampled at one plane per layer, at mid-height, so a gap below half a layer is
    // already invisible to the slicer. Being a ratio it adapts to adaptive layer height for free.
    ((ConfigOptionFloat,    gravity_contact_gap_ratio))
    // NeotkoLIBRE — Assembled Boolean mode (per-object). true = stock boolean union of the
    // object's model parts; false = the parts are sliced WITHOUT boolean union, so overlapping
    // parts keep their own perimeters. Drives clip_multipart_objects per-object in slice_volumes.
    // Set from the object context menu (LibreMode only). Default true = stock behaviour.
    ((ConfigOptionBool,     neotko_assemble_boolean))
    // NEOTKO_MIXEDFIL_SANDWICH_TAG — object-wide "MixedFilament Object" mode
    // (Sandwich Painter). true = bypass per-face painted-slot dispatch entirely;
    // every top-surface + penultimate region of the object uses an auto-generated
    // sandwich (TD-approximated colour of the object's assigned MixedFilament,
    // perimeter_override forced on). Requires the object's extruder to resolve to
    // a MixedFilament (virtual filament id); no effect otherwise.
    ((ConfigOptionBool,     mixed_filament_sandwich_mode))
    // 4-nov-2026 — receta por profundidad del MixedFilament Object (ver PrintConfig.cpp).
    ((ConfigOptionBool,     mixed_filament_depth_mode))
    ((ConfigOptionFloat,    mixed_filament_depth_max))
    ((ConfigOptionBool,     mixed_filament_depth_chamfer))
    ((ConfigOptionInt,      mixed_filament_depth_model))
    ((ConfigOptionFloat,    mixed_filament_depth_smear))
    ((ConfigOptionString,   mixed_filament_depth_max_per_mf))
    // NEOTKO_HAE_TAG s247 — Height Adaptive Effects: one serialized Z→value curve per effect
    // ("z:value[:tension]|…", see Feature/HeightAdaptive/HeightCurve.hpp). Hidden keys with no
    // widget in Tab.cpp: only the gizmo writes them. Empty = effect off, and an empty curve must
    // leave the gcode byte-identical to stock.
    //
    // ⚠️ All three live in PrintObjectConfig ON PURPOSE, including the infill width one, whose
    // underlying key (sparse_infill_line_width) is a REGION key: a PrintRegion is immutable per
    // layer range, so the curve is declared per object and applied as an override at the point of
    // consumption (LayerRegion::flow / PerimeterGenerator) instead of trying to vary the region.
    // NEOTKO_HAE_EXPANSION_TAG — gated by ORCA_DEBUG_XYPROFILE, see plan §1/§3.
    ((ConfigOptionString,   neotko_hae_xy_contour))
    ((ConfigOptionString,   neotko_hae_xy_hole))
    // NEOTKO_HAE_TAG — STEPPED by design (plan §6.2): sparse infill spacing is deliberately
    // held constant across layers so the lines stack on each other; a smooth ramp would land
    // every line on air.
    ((ConfigOptionString,   neotko_hae_infill_width))
    // NEOTKO_HAE_TAG s247 — effect C: fuzzy skin thickness by height ("fuzzy that fades away",
    // plan §11). Scales fuzzy_skin_thickness (a REGION key) per layer from an object-scope curve,
    // same override-at-the-point-of-consumption contract as the infill width one.
    ((ConfigOptionString,   neotko_hae_fuzzy_thickness))

    // NEOTKO_HAE_TAG s248 — Adaptive Effector LEVEL 0 (ADAPTIVE_EFFECTOR_PLAN.md §4). Nothing new
    // in the engine: these ride the two hooks that effect B and effect C already installed.
    //
    // The four widths go through LayerRegion::flow(role, …), which resolves the width of EVERY
    // role in one place — so this is the same override repeated, and by construction perimeters,
    // solid infill and top surface can never disagree with each other about the width of a layer.
    // ⚠️ Correction to the plan: it warned that outer_wall_line_width has a "second consumer" in
    // PerimeterGenerator. It does NOT. PerimeterGenerator receives ext_perimeter_flow/perimeter_flow
    // ALREADY BUILT by LayerRegion::flow() (LayerRegion.cpp:248/295), so the curve is inside them.
    // The second consumer was specific to sparse infill, which PerimeterGenerator reads raw out of
    // the region config to size gap fill — that one is hooked separately and stays hooked.
    // ⚠️ Only the three widths that STACK are offered (project owner, s248): sparse infill, outer
    // wall and inner wall. Internal solid infill and top surface were wired and then removed on
    // purpose — a ramp over them varies the width of the very surfaces the eye reads as flat, and
    // there is no print you want that for. LayerRegion::flow() still resolves all five roles, so
    // re-adding one is a case in the switch plus a key; the absence is a decision, not a gap.
    ((ConfigOptionString,   neotko_hae_outer_wall_width))
    ((ConfigOptionString,   neotko_hae_inner_wall_width))
    // The four extra fuzzy parameters travel in the SAME per-layer FuzzySkinConfig that already
    // carries the curved thickness, so they cost one parse each and nothing else.
    ((ConfigOptionString,   neotko_hae_fuzzy_point_distance))
    ((ConfigOptionString,   neotko_hae_fuzzy_scale))
    ((ConfigOptionString,   neotko_hae_fuzzy_octaves))
    ((ConfigOptionString,   neotko_hae_fuzzy_persistence))
)

// This object is mapped to Perl as Slic3r::Config::PrintRegion.
// NEOTKO_NEOARACHNE_TAG Inc1 (port s134) — split into Base + DERIVED. The single block hit
// 250 entries; the BOOST_PP sequence limit (256) blocks adding the 10 NeoArachne keys here.
// All original keys stay in Base untouched; the NeoArachne keys live in the derived
// PrintRegionConfig below. Code referencing PrintRegionConfig is unchanged (it gets Base + the
// NeoArachne keys by inheritance).
PRINT_CONFIG_CLASS_DEFINE(
    PrintRegionConfigBase,

    ((ConfigOptionInt,                  bottom_shell_layers))
    ((ConfigOptionInt,                  bottom_color_penetration_layers))   // Upstream Snapmaker 2.4.2
    ((ConfigOptionFloat,                bottom_shell_thickness))
    ((ConfigOptionFloat,                bridge_angle))
    ((ConfigOptionFloat,                internal_bridge_angle)) // ORCA: Internal bridge angle override
    ((ConfigOptionFloat,                bridge_flow))
    // NEOTKO_BRIDGE_TAG — s230: mm extra de expansión del bridge hacia el sólido vecino,
    // SUMADOS a la expansión automática cableada de LayerRegion::process_external_surfaces.
    ((ConfigOptionFloat,                bridge_expansion_extra))
    ((ConfigOptionFloat,                internal_bridge_flow))
    ((ConfigOptionFloats,               bridge_speed))
    ((ConfigOptionFloatsOrPercents,     internal_bridge_speed))
    ((ConfigOptionEnum<EnsureVerticalShellThickness>,   ensure_vertical_shell_thickness))
    ((ConfigOptionPercent,              top_surface_density))
    ((ConfigOptionPercent,               bottom_surface_density))
    ((ConfigOptionEnum<InfillPattern>,  top_surface_pattern))
    ((ConfigOptionEnum<InfillPattern>,  bottom_surface_pattern))
    ((ConfigOptionEnum<InfillPattern>, internal_solid_infill_pattern))
    ((ConfigOptionFloatOrPercent,       outer_wall_line_width))
    ((ConfigOptionFloats,               outer_wall_speed))
    ((ConfigOptionFloat,                infill_direction))
    ((ConfigOptionFloat,                solid_infill_direction))
    ((ConfigOptionString,               solid_infill_rotate_template))
    ((ConfigOptionBool,                 symmetric_infill_y_axis))
    ((ConfigOptionFloat,                infill_shift_step))
    ((ConfigOptionString,               sparse_infill_rotate_template))
    ((ConfigOptionPercent,              sparse_infill_density))
    ((ConfigOptionEnum<InfillPattern>,  sparse_infill_pattern))
    ((ConfigOptionFloat,                lateral_lattice_angle_1))
    ((ConfigOptionFloat,                lateral_lattice_angle_2))
    ((ConfigOptionFloat,                infill_overhang_angle))
    ((ConfigOptionBool,                 align_infill_direction_to_model))
    ((ConfigOptionString,               extra_solid_infills))
    ((ConfigOptionEnum<FuzzySkinType>,  fuzzy_skin))
    ((ConfigOptionFloat,                fuzzy_skin_thickness))
    ((ConfigOptionFloat,                fuzzy_skin_point_distance))
    ((ConfigOptionBool,                 fuzzy_skin_first_layer))
    ((ConfigOptionEnum<NoiseType>,      fuzzy_skin_noise_type))
    ((ConfigOptionEnum<FuzzySkinMode>,  fuzzy_skin_mode))
    ((ConfigOptionFloat,                fuzzy_skin_scale))
    ((ConfigOptionInt,                  fuzzy_skin_octaves))
    ((ConfigOptionFloat,                fuzzy_skin_persistence))
    ((ConfigOptionFloats,               gap_infill_speed))
    ((ConfigOptionInt,                  sparse_infill_filament))
    ((ConfigOptionFloatOrPercent,       sparse_infill_line_width))
    ((ConfigOptionPercent,              infill_wall_overlap))
    ((ConfigOptionPercent,              top_bottom_infill_wall_overlap))
    ((ConfigOptionFloatOrPercent,       external_infill_margin))   // Upstream Snapmaker 2.4.2
    ((ConfigOptionFloats,               sparse_infill_speed))
    ((ConfigOptionPercent, skeleton_infill_density))
    ((ConfigOptionPercent, skin_infill_density))
    ((ConfigOptionFloat, infill_lock_depth))
    ((ConfigOptionFloat, skin_infill_depth))
    ((ConfigOptionFloatOrPercent, skin_infill_line_width))
    ((ConfigOptionFloatOrPercent, skeleton_infill_line_width))
    ((ConfigOptionBool, infill_combination))
    // Orca:
    ((ConfigOptionFloatOrPercent,                infill_combination_max_layer_height))
    ((ConfigOptionInt,                  fill_multiline))
    // Ironing options
    ((ConfigOptionEnum<IroningType>, ironing_type))
    ((ConfigOptionEnum<InfillPattern>, ironing_pattern))
    ((ConfigOptionPercent, ironing_flow))
    ((ConfigOptionFloat, ironing_spacing))
    ((ConfigOptionFloat, ironing_inset))
    ((ConfigOptionFloat, ironing_direction))
    ((ConfigOptionFloats, ironing_speed))
    ((ConfigOptionFloat, ironing_angle))
    // Detect bridging perimeters
    ((ConfigOptionBool, detect_overhang_wall))
    ((ConfigOptionInt, wall_filament))
    ((ConfigOptionFloatOrPercent, inner_wall_line_width))
    ((ConfigOptionFloats, inner_wall_speed))
    // Total number of perimeters.
    ((ConfigOptionInt, wall_loops))
    ((ConfigOptionBool, alternate_extra_wall))
    ((ConfigOptionInt, inner_face_wall_loops)) // NEOTKO_FACEWALLS_TAG 22-dic
    ((ConfigOptionFloat, minimum_sparse_infill_area))
    ((ConfigOptionBool, neotko_disable_min_sparse_area)) // NeotkoLIBRE 3-dic
    ((ConfigOptionBool, neotko_force_solid_continuity)) // NeotkoLIBRE 10-dic
    ((ConfigOptionInt, solid_infill_filament))
    ((ConfigOptionFloatOrPercent, internal_solid_infill_line_width))
    ((ConfigOptionFloats, internal_solid_infill_speed))
    // Detect thin walls.
    ((ConfigOptionBool, detect_thin_wall))
    ((ConfigOptionFloatOrPercent, top_surface_line_width))
    ((ConfigOptionInt, top_shell_layers))
    ((ConfigOptionInt, top_color_penetration_layers))   // Upstream Snapmaker 2.4.2
    ((ConfigOptionFloat, top_shell_thickness))
    ((ConfigOptionFloats, top_surface_speed))
    //BBS
    ((ConfigOptionBools,                enable_overhang_speed))   // Upstream Snapmaker #794: por variante
    // NEOTKO_OVERHANGSHADOW_TAG / NeotkoLIBRE — Tier B (LIBREMODE.md §3): carry part of the overhang
    // slowdown over to the inner wall printed right before the overhanging outer wall, so the outer
    // wall lands on a bead that was itself laid down carefully. Ratio 0 == stock behaviour.
    ((ConfigOptionBool,                 overhang_shadow_inner_wall))
    ((ConfigOptionPercent,              overhang_shadow_speed_ratio))
    ((ConfigOptionPercent,              overhang_shadow_distance))
    ((ConfigOptionFloatsOrPercents,      overhang_1_4_speed))
    ((ConfigOptionFloatsOrPercents,      overhang_2_4_speed))
    ((ConfigOptionFloatsOrPercents,      overhang_3_4_speed))
    ((ConfigOptionFloatsOrPercents,      overhang_4_4_speed))
    ((ConfigOptionBool,                 only_one_wall_top))

    //SoftFever
    ((ConfigOptionFloatOrPercent,       min_width_top_surface))
    ((ConfigOptionBool,                 only_one_wall_first_layer))
    ((ConfigOptionFloat,                print_flow_ratio))
    ((ConfigOptionFloatOrPercent,       seam_gap))
    ((ConfigOptionBool,                 role_based_wipe_speed))
    ((ConfigOptionFloatOrPercent,       wipe_speed))
    ((ConfigOptionBool,                 wipe_on_loops))
    ((ConfigOptionBool,                 wipe_before_external_loop))
    ((ConfigOptionEnum<WallInfillOrder>, wall_infill_order))
    ((ConfigOptionBool,                 precise_outer_wall))
    ((ConfigOptionPercent,              bridge_density))
    ((ConfigOptionFloat,                 filter_out_gap_fill))
    ((ConfigOptionFloatsOrPercents,     small_perimeter_speed))
    ((ConfigOptionFloats,               small_perimeter_threshold))
    ((ConfigOptionFloat,                top_solid_infill_flow_ratio))
    ((ConfigOptionFloat,                bottom_solid_infill_flow_ratio))
    ((ConfigOptionFloatOrPercent,       infill_anchor))
    ((ConfigOptionFloatOrPercent,       infill_anchor_max))

    // Orca
    ((ConfigOptionBool,                 make_overhang_printable))
    ((ConfigOptionBool,                 extra_perimeters_on_overhangs))
    ((ConfigOptionBools,                slowdown_for_curled_perimeters))
    ((ConfigOptionBool,                 hole_to_polyhole))
    ((ConfigOptionFloatOrPercent,       hole_to_polyhole_threshold))
    ((ConfigOptionBool,                 hole_to_polyhole_twisted))
    ((ConfigOptionBool,                 overhang_reverse))
    ((ConfigOptionBool,                 overhang_reverse_internal_only))
    ((ConfigOptionFloatOrPercent,       overhang_reverse_threshold))
    ((ConfigOptionEnum<CounterboreHoleBridgingOption>, counterbore_hole_bridging))
    ((ConfigOptionEnum<WallSequence>,  wall_sequence))
    ((ConfigOptionBool,                is_infill_first))
    ((ConfigOptionBool,                small_area_infill_flow_compensation))
    ((ConfigOptionEnum<WallDirection>,  wall_direction))

    // Orca: seam slopes
    ((ConfigOptionEnum<SeamScarfType>,  seam_slope_type))
    ((ConfigOptionBool,                 seam_slope_conditional))
    ((ConfigOptionInt,                  scarf_angle_threshold))
    ((ConfigOptionFloatOrPercent,       seam_slope_start_height))
    ((ConfigOptionBool,                 seam_slope_entire_loop))
    ((ConfigOptionFloat,                seam_slope_min_length))
    ((ConfigOptionInt,                  seam_slope_steps))
    ((ConfigOptionBool,                 seam_slope_inner_walls))
    ((ConfigOptionFloatOrPercent,       scarf_joint_speed))
    ((ConfigOptionFloat,                scarf_joint_flow_ratio))
    ((ConfigOptionPercent,              scarf_overhang_threshold))

)

// NEOTKO_NEOARACHNE_TAG Inc1 (port s134) — DERIVED PrintRegionConfig: adds the NeoArachne
// per-region keys on top of PrintRegionConfigBase. Kept here (not in Base) because Base already
// holds 250 entries and the BOOST_PP sequence limit is 256. Defaults match "Neotko Hybrid v2"
// (Classic outer + Arachne interior, gap integrated). Visible in UI only when wall_generator ==
// NeoArachne AND LibreMode is active; the validator in ConfigManipulation blocks invalid combos.
PRINT_CONFIG_CLASS_DERIVED_DEFINE(
    PrintRegionConfig,
    (PrintRegionConfigBase),

    ((ConfigOptionEnum<NeoArachneWallSource>, neoarachne_outer_wall))
    ((ConfigOptionEnum<NeoArachneWallSource>, neoarachne_inner_walls))
    ((ConfigOptionEnum<NeoArachneWallSource>, neoarachne_gap_fill))
    ((ConfigOptionPercent, neoarachne_allowed_overlap_pct))
    ((ConfigOptionPercent, neoarachne_min_bead_width_pct))
    ((ConfigOptionPercent, neoarachne_max_bead_width_pct))
    ((ConfigOptionPercent, neoarachne_min_feature_size_pct))
    ((ConfigOptionBool,    neoarachne_keep_short_tails))
    ((ConfigOptionBool,    neoarachne_pin_outer_width))
    ((ConfigOptionPercent, neoarachne_bead_count_hysteresis_pct))
    // NEOTKO_NEOARACHNE_TAG v3-spine (s323) — espina tipo S3D.
    ((ConfigOptionBool,    neoarachne_spine))
    ((ConfigOptionPercent, neoarachne_spine_min_width_pct))
    ((ConfigOptionPercent, neoarachne_spine_max_width_pct))
    ((ConfigOptionFloat,   neoarachne_spine_min_length))
    ((ConfigOptionPercent, neoarachne_spine_sliver_pct))
    // NEOTKO_NEOSTROKE_TAG s332 — el cordón mínimo REAL del cabezal.
    ((ConfigOptionPercent, neostroke_bead_min_pct))
    // NEOTKO_NEOSTROKE_TAG C5b (s325) — ganchos de esquina: las ramitas del esqueleto que mueren
    // en un cruce (los sobacos de una H, los remates de un palo). Ver NeoStroke.cpp.
    ((ConfigOptionBool,    neostroke_corner_hooks))
    // NEOTKO_NEOSTROKE_TAG s326 — suelo y techo del ancho de NeoStroke, % del cabezal.
    ((ConfigOptionPercent, neostroke_min_width_pct))
    ((ConfigOptionPercent, neostroke_max_width_pct))
    // NEOTKO_NEOSTROKE_TAG s331c — referencia de TODOS los % de NeoStroke; 0 = automática.
    ((ConfigOptionFloat,   neostroke_width_ref))
    // NEOTKO_NEOSTROKE_TAG s329 — cordón más fino que la máquina sabe hacer, % de la referencia.
    ((ConfigOptionPercent, neostroke_detail_min_pct))
    // NEOTKO_NEOSTROKE_TAG s331 — curva de overlap: 0 = apagada, y la FORMA de sus dos rampas.
    ((ConfigOptionPercent, neostroke_curve_overlap))
    // NEOTKO_NEOSTROKE_TAG s331d — costura de la vuelta en U; 100 % = el hueco calculado exacto.
    // NEOTKO_NEOSTROKE_TAG s331b — tope duro del cordón y frontera del motor.
    ((ConfigOptionPercent, neostroke_max_bead_pct))        // % del cabezal; lo paga k, no el ancho
    ((ConfigOptionFloat,   neostroke_max_stroke_width))    // mm de hueco útil; más ancho = relleno
    // NEOTKO_NEOSTROKE_TAG s340 — MODO BANDA: NeoStroke sólo cubre estos mm junto al muro; el resto, relleno. 0 = auto.
    ((ConfigOptionFloat,   neostroke_band_mm))
    // NEOTKO_NEOSTROKE_TAG s332 — que cada capa no empiece por el mismo sitio, para que los cortes
    // de flujo no se apilen en vertical y el error de extrusion no se herede capa a capa.
    ((ConfigOptionBool,    neostroke_layer_jitter))
    // NEOTKO_NEOSTROKE_TAG C6 (s326) — patinaje sobre lo ya puesto y su factor de rodeo.
    ((ConfigOptionBool,    neostroke_skate))
    ((ConfigOptionFloat,   neostroke_skate_detour))
    // NEOTKO_NEOSTROKE_TAG s339 — tres mejoras del TEST25 (fotos contra G-code), POR OBJETO, apagadas = G-code de hoy:
    ((ConfigOptionPercent, neostroke_lane_overlap))        // solape lateral fijo entre carriles (caudal uniforme)
    ((ConfigOptionBool,    neostroke_end_at_junctions))    // los tramos ACABAN en los cruces, arrancan por el extremo libre
    ((ConfigOptionFloat,   neostroke_lead_in))             // mm: el tramo arranca ANTES, sobre su propio carril (s339b)
    // NEOTKO_NEOSTROKE_TAG s342 — AJUSTES POR ISLA: anclas por punto (NeoStrokeIslands.hpp). Se edita en el gizmo.
    ((ConfigOptionString,  neostroke_island_overrides))
    // NEOTKO_NEOSTROKE_TAG s336 (2_47) — tres mejoras de camino, cada una con su interruptor y
    // APAGADAS por defecto: con las tres en false el G-code es el de 2_46. Ver NeoStroke.cpp.
    ((ConfigOptionBool,    neostroke_continuous_turns))
    ((ConfigOptionBool,    neostroke_variable_k))
    ((ConfigOptionFloat,   neoarachne_transition_filter_dist_mm))

    // NEOTKO_*_TAG — moved out of PrintRegionConfigBase into this derived class
    // to stay under the MSVC C1009 macro-nesting limit (Base was 250 entries → 125).
    // Same pattern as the FullSpectrum fork. Inheritance keeps every config.<key> working.
    // NEOTKO_MULTIPASS_PRIME_TAG — prime volume (mm³) purged before each MultiPass/
    // Sandwich sublayer toolchange (read per-region by NeoTower). 0 = disabled.
    ((ConfigOptionFloat,                multipass_prime_volume))
    // ===================================================================
    // NEOTKO SANDWICH ENGINE (Fase 2 port) — ColorStitch + MultiPass + PathBlend
    // + Penultimate + Interlayer nesting. Neoweaving/MicroStitch keys NOT ported
    // (Tier B). multipass_prime_volume already lives above (increment #3).
    // ===================================================================
    // NEOTKO_NEOWEAVING_TAG — Monotonic Interlayer Nesting toggle (kept per D1;
    // re-verify no neoweaving-code dependency when ColorStitch.cpp lands).
    ((ConfigOptionBool,                   neotko_interlayer_nesting_enabled))
    // NEOTKO_NEOWEAVING_TAG — angle-lock keys consumed by Fill (_infill_direction).
    ((ConfigOptionBool,                   interlayer_neoweave_enabled))
    ((ConfigOptionEnum<NeoweaveMode>,     interlayer_neoweave_mode))
    ((ConfigOptionEnum<NeoweaveFilter>,   neoweave_filter))
    // NEOTKO_NEOWEAVING_PORT_TAG — WAVESUPPORT_PLAN.md Fase 1: numeric + infill-override keys
    // ported from FULLSPECTRUM095 (legacy) alongside NeoweaveEngine itself — the engine's
    // apply_path()/needs_weave() read these directly (ColorStitch.cpp).
    ((ConfigOptionFloat,                  interlayer_neoweave_amplitude))
    ((ConfigOptionFloat,                  interlayer_neoweave_period))
    ((ConfigOptionFloat,                  interlayer_neoweave_max_z_speed))
    ((ConfigOptionFloat,                  interlayer_neoweave_min_length))
    ((ConfigOptionInt,                    neoweave_penultimate_layers))
    ((ConfigOptionInt,                    neoweave_speed_pct))
    ((ConfigOptionEnum<InfillNeoweaveOverride>, infill_neoweave_enabled))
    ((ConfigOptionFloat,                  infill_neoweave_amplitude))
    ((ConfigOptionFloat,                  infill_neoweave_period))
    ((ConfigOptionFloat,                  infill_neoweave_max_z_speed))
    // NEOTKO_COLORSTITCH_TAG_START — Surface ColorStitch
    ((ConfigOptionBool,    interlayer_colormix_enabled))
    ((ConfigOptionInt,     interlayer_colormix_surface))
    ((ConfigOptionInt,     interlayer_colormix_tool_a))
    ((ConfigOptionInt,     interlayer_colormix_tool_b))
    ((ConfigOptionInt,     interlayer_colormix_tool_c))
    ((ConfigOptionInt,     interlayer_colormix_tool_d))
    ((ConfigOptionFloat,   interlayer_colormix_min_length))
    ((ConfigOptionString,  interlayer_colormix_pattern_top))
    ((ConfigOptionString,  interlayer_colormix_pattern_penultimate))
    ((ConfigOptionInt,     interlayer_colormix_mode))
    ((ConfigOptionInt,     interlayer_colormix_pct_a))
    ((ConfigOptionInt,     interlayer_colormix_pct_b))
    ((ConfigOptionInt,     interlayer_colormix_easing))
    ((ConfigOptionFloat,   interlayer_colormix_gamma))
    ((ConfigOptionInt,     interlayer_colormix_min_surface_lines))
    ((ConfigOptionFloat,   interlayer_colormix_overlap))
    ((ConfigOptionBool,    interlayer_colormix_invert))
    ((ConfigOptionInt,     interlayer_colormix_repetitions))
    ((ConfigOptionInt,     interlayer_colormix_penu_mode))
    ((ConfigOptionInt,     interlayer_colormix_penu_pct_a))
    ((ConfigOptionInt,     interlayer_colormix_penu_pct_b))
    ((ConfigOptionInt,     interlayer_colormix_penu_easing))
    ((ConfigOptionFloat,   interlayer_colormix_penu_gamma))
    ((ConfigOptionInt,     interlayer_colormix_penu_min_surface_lines))
    ((ConfigOptionFloat,   interlayer_colormix_penu_overlap))
    ((ConfigOptionBool,    interlayer_colormix_penu_invert))
    ((ConfigOptionInt,     interlayer_colormix_penu_repetitions))
    ((ConfigOptionInt,     interlayer_colormix_penu_band_count_a))
    ((ConfigOptionInt,     interlayer_colormix_penu_band_count_b))
    ((ConfigOptionInt,     interlayer_colormix_penu_band_count_c))
    ((ConfigOptionInt,     interlayer_colormix_penu_band_count_d))
    ((ConfigOptionInt,     interlayer_colormix_penu_tool_a))
    ((ConfigOptionInt,     interlayer_colormix_penu_tool_b))
    ((ConfigOptionInt,     interlayer_colormix_penu_tool_c))
    ((ConfigOptionInt,     interlayer_colormix_penu_tool_d))
    ((ConfigOptionInt,     interlayer_colormix_band_count_a))
    ((ConfigOptionInt,     interlayer_colormix_band_count_b))
    ((ConfigOptionInt,     interlayer_colormix_band_count_c))
    ((ConfigOptionInt,     interlayer_colormix_band_count_d))
    // NEOTKO_COLORSTITCH_TAG_START — s314: bandas en mm (Pattern mode 4). Van en la clase
    // DERIVED igual que sus gemelas en líneas, y son per-región como ellas: eso es
    // justamente el punto, porque el ancho de línea que decide el muestreo también lo es.
    ((ConfigOptionFloat,   interlayer_colormix_band_mm_a))
    ((ConfigOptionFloat,   interlayer_colormix_band_mm_b))
    ((ConfigOptionFloat,   interlayer_colormix_band_mm_c))
    ((ConfigOptionFloat,   interlayer_colormix_band_mm_d))
    ((ConfigOptionFloat,   interlayer_colormix_penu_band_mm_a))
    ((ConfigOptionFloat,   interlayer_colormix_penu_band_mm_b))
    ((ConfigOptionFloat,   interlayer_colormix_penu_band_mm_c))
    ((ConfigOptionFloat,   interlayer_colormix_penu_band_mm_d))
    // NEOTKO_COLORSTITCH_TAG — s315: escala del degradado (-1 legacy / 0 campo / >0 mm).
    ((ConfigOptionFloat,   interlayer_colormix_gradient_span_mm))
    ((ConfigOptionFloat,   interlayer_colormix_penu_gradient_span_mm))
    // NEOTKO_COLORSTITCH_TAG_END — s314
    ((ConfigOptionInt,     interlayer_colormix_top_zone))
    ((ConfigOptionInt,     interlayer_colormix_penu_zone))
    ((ConfigOptionInt,     interlayer_colormix_filament_filter))
    ((ConfigOptionBool,    interlayer_colormix_use_virtual))
    ((ConfigOptionInt,     interlayer_colormix_angle))
    ((ConfigOptionInt,     interlayer_colormix_penu_angle))
    ((ConfigOptionInt,     surface_color_mix_lane_mode))
    // NEOTKO_COLORSTITCH_TAG — Monotonic Line replan strategy for the contour connector
    // self-loop (cp_start==cp_end) micro-accumulation at acute corners (FillBase.cpp take_limited).
    ((ConfigOptionInt,     colorstitch_monotonic_replan))
    // NEOTKO_COLORSTITCH_TAG — ColorStitch on continuous Monotonic (post-hoc split in ColorStitch).
    ((ConfigOptionBool,    colorstitch_monotonic_split))
    // NEOTKO_COLORSTITCH_TAG_END
    // NEOTKO_MULTIPASS_TAG_START — MultiPass Blend (multipass_prime_volume already above)
    ((ConfigOptionBool,    multipass_enabled))
    ((ConfigOptionInt,     multipass_surface))
    ((ConfigOptionInt,     multipass_num_passes))
    ((ConfigOptionInt,     multipass_tool_1))
    ((ConfigOptionInt,     multipass_tool_2))
    ((ConfigOptionInt,     multipass_tool_3))
    ((ConfigOptionFloat,   multipass_width_ratio_1))
    ((ConfigOptionFloat,   multipass_width_ratio_2))
    ((ConfigOptionFloat,   multipass_width_ratio_3))
    ((ConfigOptionBool,    multipass_vary_pattern))
    ((ConfigOptionInt,     multipass_angle_1))
    ((ConfigOptionInt,     multipass_angle_2))
    ((ConfigOptionInt,     multipass_angle_3))
    ((ConfigOptionInt,     multipass_pa_mode))
    ((ConfigOptionFloat,   multipass_pa_value))
    ((ConfigOptionInt,     multipass_fan_1))
    ((ConfigOptionInt,     multipass_fan_2))
    ((ConfigOptionInt,     multipass_fan_3))
    ((ConfigOptionInt,     multipass_speed_pct_1))
    ((ConfigOptionInt,     multipass_speed_pct_2))
    ((ConfigOptionInt,     multipass_speed_pct_3))
    ((ConfigOptionString,  multipass_gcode_start_1))
    ((ConfigOptionString,  multipass_gcode_start_2))
    ((ConfigOptionString,  multipass_gcode_start_3))
    ((ConfigOptionString,  multipass_gcode_end_1))
    ((ConfigOptionString,  multipass_gcode_end_2))
    ((ConfigOptionString,  multipass_gcode_end_3))
    ((ConfigOptionBool,    multipass_perimeter_override))
    // NEOTKO_MULTIPASS_SURFACES_TAG — Penultimate Surface independent MultiPass config
    ((ConfigOptionBool,    penultimate_multipass_enabled))
    ((ConfigOptionInt,     penultimate_multipass_num_passes))
    ((ConfigOptionInt,     penultimate_multipass_tool_1))
    ((ConfigOptionInt,     penultimate_multipass_tool_2))
    ((ConfigOptionInt,     penultimate_multipass_tool_3))
    ((ConfigOptionFloat,   penultimate_multipass_width_ratio_1))
    ((ConfigOptionFloat,   penultimate_multipass_width_ratio_2))
    ((ConfigOptionFloat,   penultimate_multipass_width_ratio_3))
    ((ConfigOptionInt,     penultimate_multipass_angle_1))
    ((ConfigOptionInt,     penultimate_multipass_angle_2))
    ((ConfigOptionInt,     penultimate_multipass_angle_3))
    ((ConfigOptionString,  penultimate_multipass_gcode_start_1))
    ((ConfigOptionString,  penultimate_multipass_gcode_start_2))
    ((ConfigOptionString,  penultimate_multipass_gcode_start_3))
    ((ConfigOptionString,  penultimate_multipass_gcode_end_1))
    ((ConfigOptionString,  penultimate_multipass_gcode_end_2))
    ((ConfigOptionString,  penultimate_multipass_gcode_end_3))
    ((ConfigOptionBool,    penultimate_multipass_vary_pattern))
    ((ConfigOptionInt,     penultimate_multipass_fan_1))
    ((ConfigOptionInt,     penultimate_multipass_fan_2))
    ((ConfigOptionInt,     penultimate_multipass_fan_3))
    ((ConfigOptionInt,     penultimate_multipass_speed_pct_1))
    ((ConfigOptionInt,     penultimate_multipass_speed_pct_2))
    ((ConfigOptionInt,     penultimate_multipass_speed_pct_3))
    // NEOTKO_MULTIPASS_TAG_START — PathBlend: Z+flow gradient intra-path
    ((ConfigOptionBool,    multipass_path_gradient))
    ((ConfigOptionInt,     path_gradient_segments))
    ((ConfigOptionInt,     path_gradient_min_flow_pct))
    // NEOTKO_PATHBLEND_TAG_START — MultiPathBlend: independent gradient blend system
    ((ConfigOptionInt,     pathblend_num_passes))
    ((ConfigOptionInt,     pathblend_tool_1))
    ((ConfigOptionInt,     pathblend_tool_2))
    ((ConfigOptionInt,     pathblend_tool_3))
    ((ConfigOptionInt,     pathblend_tool_4))
    ((ConfigOptionFloat,   pathblend_layer_ratio_1))
    ((ConfigOptionFloat,   pathblend_layer_ratio_2))
    ((ConfigOptionFloat,   pathblend_layer_ratio_3))
    ((ConfigOptionFloat,   pathblend_layer_ratio_4))
    ((ConfigOptionFloat,   pathblend_min_ratio))
    ((ConfigOptionFloat,   pathblend_max_ratio))
    ((ConfigOptionInt,     pathblend_ease_mode))
    ((ConfigOptionInt,     pathblend_surface))
    ((ConfigOptionBool,    pathblend_invert_gradient))
    ((ConfigOptionInt,     pathblend_fill_angle))
    ((ConfigOptionString,  pathblend_top))
    ((ConfigOptionString,  pathblend_penu))
    // NEOTKO_SANDWICH_TAG — Sandwich pass-stack blob (1 coString JSON per zone).
    ((ConfigOptionString,  neotko_support_zone_gesture))   // NEOTKO_SUPPORTZONES_TAG s288
    ((ConfigOptionFloat,   neotko_zone_lean_deg))          // NEOTKO_SUPPORTZONES_TAG s299
    ((ConfigOptionBool,    neotko_zone_roof_only))         // NEOTKO_SUPPORTZONES_TAG s299c
    ((ConfigOptionBool,    neotko_zone_solid))             // NEOTKO_SUPPORTZONES_TAG s299c
    ((ConfigOptionBool,    neotko_zone_land_only))         // NEOTKO_SUPPORTZONES_TAG s299d
    ((ConfigOptionBool,    neotko_zone_legs))              // NEOTKO_SUPPORTZONES_TAG s344f
    ((ConfigOptionBool,    neotko_support_cut))            // NEOTKO_SUPPORTZONES_TAG s343e — bloqueador que corta columnas
    ((ConfigOptionString,  neotko_surface_passes_top))
    ((ConfigOptionString,  neotko_surface_passes_penu))
    // NEOTKO_ALHCOLOR_TAG — Fase 5.3: slope-perimeter recolor blob (JSON array of
    // {z_lo_mm, z_hi_mm, tool_per_perimeter[]}), written per-object by the Precision ALH
    // gizmo when its opt-in toggle is on; consumed by GCode/ToolOrdering in Fase 5.4 only.
    ((ConfigOptionString,  neotko_slope_perimeter_recolor))
    ((ConfigOptionBool,    neotko_alh_adapt_to_color))
    ((ConfigOptionBool,    neotko_alh_slope_recolor))
    // NEOTKO_SANDWICH_ENGINE_TAG_END
    // NEOTKO_TEXTUREBUMP_TAG_START — Texture Bump Mapping: deterministic image-driven relief,
    // reuses the Fuzzy Skin apply point (post-Arachne, per ExtrusionLine junctions) but samples a
    // grayscale PNG instead of noise. See docs/ATTRIBUTION_TEXTURE_BUMP.md.
    ((ConfigOptionEnum<TextureBumpType>,       texture_bump))
    ((ConfigOptionString,                      texture_bump_image_path))
    ((ConfigOptionEnum<TextureProjectionMode>, texture_bump_projection_mode))
    ((ConfigOptionEnum<TextureProjectionAxis>, texture_bump_axis))
    ((ConfigOptionFloat,                       texture_bump_scale))
    ((ConfigOptionInt,                         texture_bump_repeat_u))
    ((ConfigOptionFloat,                       texture_bump_thickness))
    ((ConfigOptionFloat,                       texture_bump_point_distance))
    ((ConfigOptionBool,                        texture_bump_first_layer))
    ((ConfigOptionFloat,                       texture_bump_max_angle))
    ((ConfigOptionFloat,                       texture_bump_blur_strength))
    // NEOTKO_TEXTUREBUMP_TAG_END
    // NEOTKO_NEOSTITCH_TAG_START — Z-Stitch Interlock: mechanical layer-to-layer interlock that
    // never changes Z (notch/fill alternating along the target wall). See
    // docs/FUTURE/NEOSTITCH_PLAN.md §3.1/§5.3 for the model these 9 keys implement.
    ((ConfigOptionEnum<NeoStitchTarget>, neostitch))
    ((ConfigOptionFloat,                 neostitch_depth))
    ((ConfigOptionFloat,                 neostitch_flat_length))
    ((ConfigOptionFloat,                 neostitch_ramp_length))
    ((ConfigOptionFloat,                 neostitch_period))
    ((ConfigOptionPercent,               neostitch_flow))
    ((ConfigOptionInt,                   neostitch_skip_layers))
    // NEOTKO_NEOSTITCH_TAG — F2b (plan §5.3): "real drop" recipe -- fill contained inside the
    // notch (shorter, by a margin) instead of bridging its shoulders, and fill segments printed
    // slower (Klipper regulates pressure over a non-constant flow -- empirical 75%, not a naive
    // 50% from double-flow).
    ((ConfigOptionFloat,                 neostitch_fill_margin))
    ((ConfigOptionFloatOrPercent,        neostitch_fill_speed))
    // NEOTKO_NEOSTITCH_TAG_END
    // NEOTKO_ZBUMP_TAG_START — Top Surface Z relief, own module (Feature/ZBump/), independent
    // of Texture Bump/PathBlend (no shared code). See docs/WIP/ZBUMP_TOP_SURFACE_PLAN.md.
    ((ConfigOptionBool,    zbump_enabled))
    ((ConfigOptionString,  zbump_image_path))
    ((ConfigOptionFloat,   zbump_thickness))
    ((ConfigOptionFloat,   zbump_scale))
    ((ConfigOptionInt,     zbump_repeat))
    ((ConfigOptionFloat,   zbump_offset_x))
    ((ConfigOptionFloat,   zbump_offset_y))
    ((ConfigOptionFloat,   zbump_edge_margin))
    ((ConfigOptionFloat,   zbump_max_slope))
    ((ConfigOptionBool,    zbump_first_layer))
    ((ConfigOptionFloat,   zbump_relief_segment))
    ((ConfigOptionInt,     zbump_max_passes))
    // NEOTKO_ZBUMP_TAG_END
    NEOTKO_PRIVATE_REGION_CONFIG_OPTIONS
)

PRINT_CONFIG_CLASS_DEFINE(
    MachineEnvelopeConfig,

    // Orca: whether emit machine limits into the beginning of the G-code.
    ((ConfigOptionBool,                 emit_machine_limits_to_gcode))
    // M201 X... Y... Z... E... [mm/sec^2]
    ((ConfigOptionFloats,               machine_max_acceleration_x))
    ((ConfigOptionFloats,               machine_max_acceleration_y))
    ((ConfigOptionFloats,               machine_max_acceleration_z))
    ((ConfigOptionFloats,               machine_max_acceleration_e))
    // M203 X... Y... Z... E... [mm/sec]
    ((ConfigOptionFloats,               machine_max_speed_x))
    ((ConfigOptionFloats,               machine_max_speed_y))
    ((ConfigOptionFloats,               machine_max_speed_z))
    ((ConfigOptionFloats,               machine_max_speed_e))

    // M204 P... R... T...[mm/sec^2]
    ((ConfigOptionFloats,               machine_max_acceleration_extruding))
    ((ConfigOptionFloats,               machine_max_acceleration_retracting))
    ((ConfigOptionFloats,               machine_max_acceleration_travel))

    // M205 X... Y... Z... E... [mm/sec]
    ((ConfigOptionFloats,               machine_max_jerk_x))
    ((ConfigOptionFloats,               machine_max_jerk_y))
    ((ConfigOptionFloats,               machine_max_jerk_z))
    ((ConfigOptionFloats,               machine_max_jerk_e))
    // M205 J... [mm]
    ((ConfigOptionFloats,               machine_max_junction_deviation))
    // M205 T... [mm/sec]
    ((ConfigOptionFloats,               machine_min_travel_rate))
    // M205 S... [mm/sec]
    ((ConfigOptionFloats,               machine_min_extruding_rate))

    //resonance avoidance ported from qidi slicer
    ((ConfigOptionBool,                 resonance_avoidance))
    ((ConfigOptionFloat,                min_resonance_avoidance_speed))
    ((ConfigOptionFloat,                max_resonance_avoidance_speed))
)

// This object is mapped to Perl as Slic3r::Config::GCode.
PRINT_CONFIG_CLASS_DEFINE(
    GCodeConfig,

    ((ConfigOptionString,              before_layer_change_gcode)) 
    ((ConfigOptionString,              printing_by_object_gcode)) 
    ((ConfigOptionFloats,              deretraction_speed))
    //BBS
    ((ConfigOptionBool,                enable_arc_fitting))
    ((ConfigOptionString,              machine_end_gcode))
    ((ConfigOptionStrings,             filament_end_gcode))
    ((ConfigOptionFloats,              filament_flow_ratio))
    ((ConfigOptionBools,               enable_pressure_advance))
    ((ConfigOptionFloats,              pressure_advance))
    // Orca: adaptive pressure advance and calibration model
    ((ConfigOptionBools,                adaptive_pressure_advance))
    ((ConfigOptionBools,                adaptive_pressure_advance_overhangs))
    ((ConfigOptionStrings,             adaptive_pressure_advance_model))
    ((ConfigOptionFloats,              adaptive_pressure_advance_bridges))
    //
    ((ConfigOptionFloat,               fan_kickstart))
    ((ConfigOptionBool,                fan_speedup_overhangs))
    ((ConfigOptionFloat,               fan_speedup_time))
    ((ConfigOptionFloats,              filament_diameter))
    ((ConfigOptionFloats,              filament_density))
    ((ConfigOptionStrings,             filament_type))
    ((ConfigOptionBools,               filament_soluble))
    ((ConfigOptionBools,               filament_is_support))
    ((ConfigOptionFloats,              filament_cost))
    ((ConfigOptionStrings,             default_filament_colour))
    ((ConfigOptionInts,                temperature_vitrification))  //BBS
    ((ConfigOptionBools,               filament_is_high_temperature))
    ((ConfigOptionFloats,              filament_max_volumetric_speed))
    ((ConfigOptionInts,                required_nozzle_HRC))
    // BBS
    ((ConfigOptionBool,                scan_first_layer))
    ((ConfigOptionPoints,              thumbnail_size))
    // ((ConfigOptionBool,                spaghetti_detector))
    ((ConfigOptionBool,                gcode_add_line_number))
    ((ConfigOptionBool,                bbl_bed_temperature_gcode))
    ((ConfigOptionEnum<GCodeFlavor>,   gcode_flavor))

    ((ConfigOptionFloat,               time_cost)) 
    ((ConfigOptionString,              layer_change_gcode))
    ((ConfigOptionString,              time_lapse_gcode))

    ((ConfigOptionFloats,              max_volumetric_extrusion_rate_slope))
    ((ConfigOptionFloats,              max_volumetric_extrusion_rate_slope_segment_length))
    ((ConfigOptionBools,               extrusion_rate_smoothing_external_perimeter_only))

    
    ((ConfigOptionPercents,            retract_before_wipe))
    ((ConfigOptionFloats,              retraction_length))
    ((ConfigOptionFloats,              retract_length_toolchange))
    ((ConfigOptionInt,                 enable_long_retraction_when_cut))
    ((ConfigOptionFloats,              retraction_distances_when_cut))
    ((ConfigOptionBools,               long_retractions_when_cut))
    ((ConfigOptionFloats,              z_hop))
    // BBS
    ((ConfigOptionBools,               z_hop_when_prime))
    ((ConfigOptionEnumsGeneric,        z_hop_types))
    ((ConfigOptionFloats,              travel_slope))
    ((ConfigOptionFloats,              retract_lift_above))
    ((ConfigOptionFloats,              retract_lift_below))
    ((ConfigOptionEnumsGeneric,        retract_lift_enforce))
    ((ConfigOptionFloats,              retract_restart_extra))
    ((ConfigOptionFloats,              retract_restart_extra_toolchange))
    ((ConfigOptionFloats,              retraction_speed))
    ((ConfigOptionString,              machine_start_gcode))
    ((ConfigOptionStrings,             filament_start_gcode))
    ((ConfigOptionBool,                single_extruder_multi_material))
    ((ConfigOptionBool,                manual_filament_change))
    ((ConfigOptionBool,                single_extruder_multi_material_priming))
    ((ConfigOptionBool,                wipe_tower_no_sparse_layers))
    ((ConfigOptionString,              change_filament_gcode))
    ((ConfigOptionString,              change_extrusion_role_gcode))
    ((ConfigOptionFloats,              travel_speed))
    ((ConfigOptionFloat,               travel_speed_z))
    ((ConfigOptionBool,                silent_mode))
    ((ConfigOptionString,              machine_pause_gcode))
    ((ConfigOptionString,              template_custom_gcode))
    //BBS
    ((ConfigOptionEnum<NozzleType>,    nozzle_type))
    ((ConfigOptionInt,                 nozzle_hrc))
    ((ConfigOptionBool,                auxiliary_fan))
    ((ConfigOptionBool,                support_air_filtration))
    ((ConfigOptionEnum<PrinterStructure>,printer_structure))
    ((ConfigOptionBool,                support_chamber_temp_control))


    // SoftFever
    ((ConfigOptionBool,                use_firmware_retraction))
    ((ConfigOptionBool,                use_relative_e_distances))
    ((ConfigOptionBools,               accel_to_decel_enable))
    ((ConfigOptionPercents,            accel_to_decel_factor))
    ((ConfigOptionFloatsOrPercents,    initial_layer_travel_speed))
    ((ConfigOptionBool,                bbl_calib_mark_logo))
    ((ConfigOptionBool,                disable_m73))

    // Orca: mmu
    ((ConfigOptionFloat,               cooling_tube_retraction))
    ((ConfigOptionFloat,               cooling_tube_length))
    ((ConfigOptionBool,                high_current_on_filament_swap))
    ((ConfigOptionFloat,               parking_pos_retraction))
    ((ConfigOptionFloat,               extra_loading_move))
    ((ConfigOptionFloat,               machine_load_filament_time))
    ((ConfigOptionFloat,               machine_tool_change_time))
    ((ConfigOptionBool,                tool_change_temprature_wait))
    ((ConfigOptionFloat,               machine_unload_filament_time))
    ((ConfigOptionFloats,              filament_loading_speed))
    ((ConfigOptionFloats,              filament_loading_speed_start))
    ((ConfigOptionFloats,              filament_unloading_speed))
    ((ConfigOptionFloats,              filament_unloading_speed_start))
    ((ConfigOptionFloats,              filament_toolchange_delay))
    ((ConfigOptionInts,                filament_cooling_moves))
    ((ConfigOptionFloats,              filament_cooling_initial_speed))
    ((ConfigOptionFloats,              filament_minimal_purge_on_wipe_tower))
    ((ConfigOptionFloats,              filament_cooling_final_speed))
    ((ConfigOptionStrings,             filament_ramming_parameters))
    ((ConfigOptionBools,               filament_multitool_ramming))
    ((ConfigOptionFloats,              filament_multitool_ramming_volume))
    ((ConfigOptionFloats,              filament_multitool_ramming_flow))
    ((ConfigOptionFloats,              filament_stamping_loading_speed))
    ((ConfigOptionFloats,              filament_stamping_distance))
    ((ConfigOptionFloats, filament_tower_interface_pre_extrusion_dist))
    ((ConfigOptionFloats, filament_tower_interface_pre_extrusion_length))
    ((ConfigOptionInts, filament_tower_interface_print_temp))
    ((ConfigOptionBool,                purge_in_prime_tower))
    ((ConfigOptionBool,                enable_filament_ramming))
    ((ConfigOptionFloat,                ramming_line_width_ratio))
    ((ConfigOptionBool,                enable_change_pressure_when_wiping))
    ((ConfigOptionFloat,                ramming_pressure_advance_value))
    ((ConfigOptionBool,                support_multi_bed_types))

    // Small Area Infill Flow Compensation
    ((ConfigOptionStrings,              small_area_infill_flow_compensation_model))

    ((ConfigOptionBool,                has_scarf_joint_seam))

    // Snapmaker: flow-variant
    ((ConfigOptionEnumsGeneric,        filament_volume_type))
    ((ConfigOptionEnumsGeneric,        nozzle_volume_type))
    ((ConfigOptionString,              filament_grouping_mode))
    ((ConfigOptionInt,                 project_schema_version))
    ((ConfigOptionStrings,             filament_flow_support))
    ((ConfigOptionStrings,             process_flow_support))
    ((ConfigOptionStrings,             printer_flow_support))
    ((ConfigOptionInts,                filament_flow_step_size))
)

// This object is mapped to Perl as Slic3r::Config::Print.
PRINT_CONFIG_CLASS_DERIVED_DEFINE(
    PrintConfig,
    (MachineEnvelopeConfig, GCodeConfig),

    //BBS
    ((ConfigOptionInts,               additional_cooling_fan_speed))
    ((ConfigOptionBool,               reduce_crossing_wall))
    ((ConfigOptionFloatOrPercent,     max_travel_detour_distance))
    ((ConfigOptionPoints,             printable_area))
    //BBS: add bed_exclude_area
    ((ConfigOptionPoints,             bed_exclude_area))
    ((ConfigOptionPoints,             head_wrap_detect_zone))
    // BBS
    ((ConfigOptionString,             bed_custom_texture))
    ((ConfigOptionString,             bed_custom_model))
    ((ConfigOptionEnum<BedType>,      curr_bed_type))
    ((ConfigOptionInts,               cool_plate_temp))
    ((ConfigOptionInts,               textured_cool_plate_temp))
    ((ConfigOptionInts,               supertack_plate_temp))
    ((ConfigOptionInts,               eng_plate_temp))
    ((ConfigOptionInts,               hot_plate_temp)) // hot is short for high temperature
    ((ConfigOptionInts,               textured_plate_temp))
    ((ConfigOptionInts,               graphic_effect_plate_temp))
    ((ConfigOptionInts,               supertack_plate_temp_initial_layer))
    ((ConfigOptionInts,               cool_plate_temp_initial_layer))
    ((ConfigOptionInts,               textured_cool_plate_temp_initial_layer))
    ((ConfigOptionInts,               eng_plate_temp_initial_layer))
    ((ConfigOptionInts,               hot_plate_temp_initial_layer)) // hot is short for high temperature
    ((ConfigOptionInts,               textured_plate_temp_initial_layer))
    ((ConfigOptionInts,               graphic_effect_plate_temp_initial_layer))
    ((ConfigOptionBools,              enable_overhang_bridge_fan))
    ((ConfigOptionInts,               overhang_fan_speed))
    ((ConfigOptionEnumsGeneric,       overhang_fan_threshold))
    ((ConfigOptionEnum<PrintSequence>,print_sequence))
    ((ConfigOptionEnum<PrintOrder>,   print_order))
    ((ConfigOptionInts,               first_layer_print_sequence))
    ((ConfigOptionInts,               other_layers_print_sequence))
    ((ConfigOptionInt,                other_layers_print_sequence_nums))
    ((ConfigOptionBools,              slow_down_for_layer_cooling))
    ((ConfigOptionInts,               close_fan_the_first_x_layers))
    ((ConfigOptionEnum<DraftShield>,  draft_shield))
    ((ConfigOptionFloat,              extruder_clearance_height_to_rod))//BBs
    ((ConfigOptionFloat,              extruder_clearance_height_to_lid))//BBS
    ((ConfigOptionFloat,              extruder_clearance_radius))
    ((ConfigOptionFloat,              nozzle_height))
    ((ConfigOptionStrings,            extruder_colour))
    ((ConfigOptionPoints,             extruder_offset))
    ((ConfigOptionBools,              reduce_fan_stop_start_freq))
    ((ConfigOptionBools,              dont_slow_down_outer_wall))
    ((ConfigOptionFloats,             fan_cooling_layer_time))
    ((ConfigOptionStrings,            filament_colour))
    ((ConfigOptionStrings,            filament_multi_colors))
    ((ConfigOptionInts,               filament_colour_mode))
    ((ConfigOptionBools,              activate_air_filtration))
    ((ConfigOptionInts,               during_print_exhaust_fan_speed))
    ((ConfigOptionInts,               complete_print_exhaust_fan_speed))
    ((ConfigOptionFloatOrPercent,     initial_layer_line_width))
    ((ConfigOptionFloat,              initial_layer_print_height))
    ((ConfigOptionFloats,             initial_layer_speed))

    //BBS
    ((ConfigOptionFloats,             initial_layer_infill_speed))
    ((ConfigOptionInts,               nozzle_temperature_initial_layer))
    ((ConfigOptionInts,               full_fan_speed_layer))
    ((ConfigOptionFloats,               fan_max_speed))
    ((ConfigOptionFloats,             max_layer_height))
    ((ConfigOptionFloats,               fan_min_speed))
    ((ConfigOptionFloats,             min_layer_height))
    ((ConfigOptionFloat,              printable_height))
    ((ConfigOptionPoint,              best_object_pos))
    ((ConfigOptionFloats,             slow_down_min_speed))
    ((ConfigOptionFloats,             nozzle_diameter))
    ((ConfigOptionBool,               reduce_infill_retraction))
    ((ConfigOptionBool,               ooze_prevention))
    ((ConfigOptionString,             filename_format))
    ((ConfigOptionStrings,            post_process))
    // NEOTKO_GCODE_REPROCESSOR — internal JSON blob storing Expert G-code Reprocessor rules
    // (layer-ranged M220/SET_GCODE_OFFSET/etc injection). Not a real slicing parameter, dev-only,
    // never rendered in any Tab. See libslic3r/GCode/ExpertGCodeReprocessor.cpp for the consumer.
    ((ConfigOptionString,             expert_gcode_reprocessor_rules))
    ((ConfigOptionFloat,              mixed_color_layer_height_a))
    ((ConfigOptionFloat,              mixed_color_layer_height_b))
    ((ConfigOptionBool,               mixed_filament_gradient_mode))
    ((ConfigOptionFloat,              mixed_filament_height_lower_bound))
    ((ConfigOptionFloat,              mixed_filament_height_upper_bound))
    ((ConfigOptionBool,               mixed_filament_advanced_dithering))
    ((ConfigOptionFloat,              mixed_filament_pointillism_pixel_size))
    ((ConfigOptionFloat,              mixed_filament_pointillism_line_gap))
    ((ConfigOptionBool,               mixed_filament_component_bias_enabled))
    ((ConfigOptionFloat,              mixed_filament_surface_indentation))
    ((ConfigOptionBool,               mixed_filament_region_collapse))
    ((ConfigOptionString,             mixed_filament_definitions))
    ((ConfigOptionFloat,              dithering_z_step_size))
    ((ConfigOptionBool,               dithering_local_z_mode))
    ((ConfigOptionBool,               dithering_local_z_whole_objects))
    ((ConfigOptionBool,               dithering_local_z_infill))
    ((ConfigOptionBool,               dithering_local_z_direct_multicolor))
    ((ConfigOptionBool,               dithering_step_painted_zones_only))
    ((ConfigOptionString,             printer_model))
    ((ConfigOptionFloat,              resolution))
    ((ConfigOptionFloats,             retraction_minimum_travel))
    ((ConfigOptionBools,              retract_when_changing_layer))
    ((ConfigOptionFloat,              skirt_distance))
    ((ConfigOptionInt,                skirt_height))
    ((ConfigOptionInt,                skirt_loops))
    ((ConfigOptionEnum<SkirtType>,    skirt_type))
    ((ConfigOptionFloat,              skirt_speed))
    ((ConfigOptionBool,               single_loop_draft_shield))
    ((ConfigOptionFloat,              min_skirt_length))
    ((ConfigOptionFloats,             slow_down_layer_time))
    ((ConfigOptionBool,               spiral_mode))
    ((ConfigOptionBool,               spiral_mode_smooth))
    ((ConfigOptionFloatOrPercent,     spiral_mode_max_xy_smoothing))
    ((ConfigOptionFloat,              spiral_finishing_flow_ratio))
    ((ConfigOptionFloat,              spiral_starting_flow_ratio))
    ((ConfigOptionInt,                standby_temperature_delta))
    ((ConfigOptionFloat,                preheat_time))
    // NEOTKO_TOOLSLEEP_TAG s294 — "Turn off unused hotends fully (0 C)". Slice-time mirror of the
    // app_config "neotko_idle_tool_power_down" toggle (Bed and Nozzle Extras, sidebar Printer).
    // Lives here (PrintConfig) and NOT in any Snapmaker profile: GCodeProcessor::apply_config takes
    // a const PrintConfig&, and keeping it out of the presets is the whole point — see
    // docs/FUTURE/IDLE_TOOL_POWER_DOWN.md. false = stock, byte-identical gcode.
    ((ConfigOptionBool,               neotko_idle_tool_power_down))
    // NEOTKO_TOOLSLEEP_TAG s294 — "Extra Energy Save": widens the rule above from "never used
    // again" to "any park long enough that the preheat can bring it back in time". Same mirror,
    // same reason. Requires neotko_idle_tool_power_down to be on.
    ((ConfigOptionBool,               neotko_idle_tool_deep_sleep))
    // NEOTKO_PRINTORDER_TAG 2_49 — «Print order (Experimental)». Slice-time mirrors written by
    // Plater::priv::neotko_full_config(), never in a preset. _manual = LibreMode is on; _ranks =
    // one number per Model::objects index (0 = Free), rebuilt from ModelObject::neotko_print_rank
    // on every apply. Both only touch G-code export (Print.cpp steps_gcode). No ranks => stock.
    ((ConfigOptionBool,               neotko_print_order_manual))
    ((ConfigOptionInts,               neotko_print_order_ranks))
    // Parts: one number per ModelVolume, objects in Model::objects order, each object's volumes in
    // their own order, flattened (ModelVolume::neotko_print_rank). 0 = Free.
    ((ConfigOptionInts,               neotko_print_order_part_ranks))
    ((ConfigOptionInt,                delta_temperature))
    ((ConfigOptionInt,                preheat_steps))
    ((ConfigOptionInts,               nozzle_temperature))
    ((ConfigOptionBools,              wipe))
    // BBS
    ((ConfigOptionInts,               nozzle_temperature_range_low))
    ((ConfigOptionInts,               nozzle_temperature_range_high))
    ((ConfigOptionFloats,             wipe_distance))
    ((ConfigOptionBool,               enable_prime_tower))
    ((ConfigOptionBool,               enable_tower_interface_features))
    ((ConfigOptionBool,               enable_tower_interface_cooldown_during_tower))
    // BBS: change wipe_tower_x and wipe_tower_y data type to floats to add partplate logic
    ((ConfigOptionFloats,             wipe_tower_x))
    ((ConfigOptionFloats,             wipe_tower_y))
    ((ConfigOptionFloat,              prime_tower_width))
    ((ConfigOptionFloat,              wipe_tower_per_color_wipe))
    ((ConfigOptionFloat,              wipe_tower_rotation_angle))
    ((ConfigOptionFloat,              prime_tower_brim_width))
    ((ConfigOptionBool,               prime_tower_brim_chamfer))
    ((ConfigOptionFloat,              prime_tower_brim_chamfer_max_width))
    ((ConfigOptionFloat,              wipe_tower_bridging))
    ((ConfigOptionPercent,            wipe_tower_extra_flow))
    ((ConfigOptionFloat,              local_z_wipe_tower_purge_lines))
    ((ConfigOptionFloats,             flush_volumes_matrix))
    ((ConfigOptionFloats,             flush_volumes_vector))

    // Orca: mmu support
    ((ConfigOptionFloat,              wipe_tower_cone_angle))
    ((ConfigOptionPercent,            wipe_tower_extra_spacing))
    ((ConfigOptionFloat,              wipe_tower_max_purge_speed))
    ((ConfigOptionEnum<WipeTowerWallType>,    wipe_tower_wall_type))
    ((ConfigOptionFloat,              wipe_tower_extra_rib_length))
    ((ConfigOptionFloat,              wipe_tower_rib_width))
    ((ConfigOptionBool,               wipe_tower_fillet_wall))
    ((ConfigOptionBool,               wipe_tower_wall_gap))
    ((ConfigOptionBool,               prime_tower_enable_framework))
    ((ConfigOptionInt,                wipe_tower_filament))
    ((ConfigOptionFloats,             wiping_volumes_extruders))
    ((ConfigOptionInts,       idle_temperature))
    ((ConfigOptionFloats, filament_tower_ironing_area))
    // NEOTKO_NEOTOWER_TAG_START — NeoTower post-slice wipe tower planner + options
    ((ConfigOptionBool,               neotko_wipe_tower))
    ((ConfigOptionFloat,              neotower_purge_compaction))
    ((ConfigOptionEnum<NeoTowerType>, neotko_tower_type))
    ((ConfigOptionBool,               neotower_zigurat))
    NEOTKO_PRIVATE_PRINT_CONFIG_OPTIONS
    ((ConfigOptionBool,               neotower_variable_layer_height))
    ((ConfigOptionBool,               neotko_stacked_real_layers)) // NEOTKO_GRAVITY_TAG s363
    ((ConfigOptionBool,               neotower_no_ramming))
    // NEOTKO_NEOTOWER_TAG_END

    // NEOTKO_MIXEDFIL_SANDWICH_TAG — slice-time mirror of the TD-per-tool scalars
    // (app_config "neotko_td_1".."neotko_td_4", GUI-only). Injected by the GUI at
    // Plater::update_background_process (same site/pattern as neotko_libre_mode)
    // so ColorStitch.cpp (pure engine, no wxWidgets) can build ColorSci
    // Material[4] for the "MixedFilament Object" auto-sandwich without reaching
    // into app_config. 4 values, default 1.0 (opaque) each.
    ((ConfigOptionFloats,             neotko_td_mirror))
    // NEOTKO_VNOZZLE_TAG — «Virtual nozzles (Experimental)», Bed and Nozzle Extras. Slice-time
    // mirrors written by Plater::priv::neotko_full_config(), never in a preset. When enabled,
    // nozzle_diameter already holds the PHYSICAL nozzles (the engine slices with them);
    // _declared keeps what the profile/machine believe, so the G-code config block (read by
    // Moonraker -> NOZZLE_DIAMETER_LIST -> firmware) still says the declared values.
    // docs/FUTURE/MIXED_NOZZLE_02_04_PLAN.md. Disabled => stock, byte-identical G-code.
    ((ConfigOptionBool,               neotko_vnozzle_enabled))
    ((ConfigOptionFloats,             neotko_vnozzle_declared))
    ((ConfigOptionFloats,             neotko_vnozzle_first_layer))
    ((ConfigOptionFloats,             neotko_vnozzle_width_pct))
    ((ConfigOptionFloat,              neotko_vnozzle_pass_pct))
    ((ConfigOptionString,             neotko_vnozzle_project))
    ((ConfigOptionBool,               neotko_vnozzle_auto))
    ((ConfigOptionFloats,             neotko_vnozzle_ref_width))
    ((ConfigOptionInts, filament_adhesiveness_category))

    // BBS: wipe tower is only used for priming
    ((ConfigOptionFloat,              prime_volume))
    ((ConfigOptionFloat,              flush_multiplier))
    ((ConfigOptionFloat,              z_offset))
    // BBS: project filaments
    ((ConfigOptionFloats,             filament_colour_new))
    // BBS: not in any preset, calculated before slicing
    ((ConfigOptionFloat,              nozzle_volume))
    ((ConfigOptionPoints,             start_end_points))
    ((ConfigOptionEnum<TimelapseType>,    timelapse_type))
    ((ConfigOptionString,             thumbnails))
    // BBS: move from PrintObjectConfig
    ((ConfigOptionBool, independent_support_layer_height))
    // SoftFever
    ((ConfigOptionPercents,            filament_shrink))
    ((ConfigOptionPercents,            filament_shrinkage_compensation_z))
    ((ConfigOptionBool,                gcode_label_objects))
    ((ConfigOptionBool,                exclude_object))
    ((ConfigOptionBool,                gcode_comments))
    ((ConfigOptionInts,                slow_down_layers))
    ((ConfigOptionInts,                support_material_interface_fan_speed))
    ((ConfigOptionInts,                internal_bridge_fan_speed)) // ORCA: Add support for separate internal bridge fan speed control
    ((ConfigOptionInts,                ironing_fan_speed))
    // Orca: notes for profiles from PrusaSlicer
    ((ConfigOptionStrings,             filament_notes))
    ((ConfigOptionString,              notes))
    ((ConfigOptionString,              printer_notes))

    ((ConfigOptionBools,               activate_chamber_temp_control))
    ((ConfigOptionInts ,               chamber_temperature))
    
    // Orca: support adaptive bed mesh
    ((ConfigOptionFloat,               preferred_orientation))
    ((ConfigOptionPoint,               bed_mesh_min))
    ((ConfigOptionPoint,               bed_mesh_max))
    ((ConfigOptionPoint,               bed_mesh_probe_distance))
    ((ConfigOptionFloat,               adaptive_bed_mesh_margin))

    // SoftFever: developer switch for cross-region overlap carving (2.4.1 per-layer area rule)
    ((ConfigOptionBool,                enable_overlap_area_carving))


)

// This object is mapped to Perl as Slic3r::Config::Full.
PRINT_CONFIG_CLASS_DERIVED_DEFINE0(
    FullPrintConfig,
    (PrintObjectConfig, PrintRegionConfig, PrintConfig)
)

// NEOTKO_NEOTOWER_TAG s352o — SINGLE OWNER of "how much does a Sandwich sublayer toolchange
// purge" (MultiPass / ColorStitch / PathBlend sublayers). Every reader goes through here:
//   private tower  → the print's "Prime volume": one purge knob for every toolchange, and the
//                    hidden "Sandwich Purge" can no longer switch the sublayer primes off.
//   Classic / NeoTower → the region's "Sandwich Purge" (multipass_prime_volume), as always.
// 0 still means "no sublayer prime on the tower".
inline float neotko_sandwich_purge_volume(const PrintConfig& print_config, const PrintRegionConfig& region_config)
{
    if (print_config.neotko_tower_type.value == nttPrivate)
        return float(std::max(0., print_config.prime_volume.value));
    return float(region_config.multipass_prime_volume.value);
}

// Validate the FullPrintConfig. Returns an empty string on success, otherwise an error message is returned.
std::map<std::string, std::string> validate(const FullPrintConfig &config, bool under_cli = false);

PRINT_CONFIG_CLASS_DEFINE(
    SLAPrintConfig,
    ((ConfigOptionString,     filename_format))
)

PRINT_CONFIG_CLASS_DEFINE(
    SLAPrintObjectConfig,

    ((ConfigOptionFloat, layer_height))

    //Number of the layers needed for the exposure time fade [3;20]
    ((ConfigOptionInt,  faded_layers))/*= 10*/

    ((ConfigOptionFloat, slice_closing_radius))

    // Enabling or disabling support creation
    ((ConfigOptionBool,  supports_enable))

    // Diameter in mm of the pointing side of the head.
    ((ConfigOptionFloat, support_head_front_diameter))/*= 0.2*/

    // How much the pinhead has to penetrate the model surface
    ((ConfigOptionFloat, support_head_penetration))/*= 0.2*/

    // Width in mm from the back sphere center to the front sphere center.
    ((ConfigOptionFloat, support_head_width))/*= 1.0*/

    // Radius in mm of the support pillars.
    ((ConfigOptionFloat, support_pillar_diameter))/*= 0.8*/

    // The percentage of smaller pillars compared to the normal pillar diameter
    // which are used in problematic areas where a normal pilla cannot fit.
    ((ConfigOptionPercent, support_small_pillar_diameter_percent))

    // How much bridge (supporting another pinhead) can be placed on a pillar.
    ((ConfigOptionInt,   support_max_bridges_on_pillar))

    // How the pillars are bridged together
    ((ConfigOptionEnum<SLAPillarConnectionMode>, support_pillar_connection_mode))

    // Generate only ground facing supports
    ((ConfigOptionBool, support_buildplate_only))

    // TODO: unimplemented at the moment. This coefficient will have an impact
    // when bridges and pillars are merged. The resulting pillar should be a bit
    // thicker than the ones merging into it. How much thicker? I don't know
    // but it will be derived from this value.
    ((ConfigOptionFloat, support_pillar_widening_factor))

    // Radius in mm of the pillar base.
    ((ConfigOptionFloat, support_base_diameter))/*= 2.0*/

    // The height of the pillar base cone in mm.
    ((ConfigOptionFloat, support_base_height))/*= 1.0*/

    // The minimum distance of the pillar base from the model in mm.
    ((ConfigOptionFloat, support_base_safety_distance)) /*= 1.0*/

    // The default angle for connecting support sticks and junctions.
    ((ConfigOptionFloat, support_critical_angle))/*= 45*/

    // The max length of a bridge in mm
    ((ConfigOptionFloat, support_max_bridge_length))/*= 15.0*/

    // The max distance of two pillars to get cross linked.
    ((ConfigOptionFloat, support_max_pillar_link_distance))

    // The elevation in Z direction upwards. This is the space between the pad
    // and the model object's bounding box bottom. Units in mm.
    ((ConfigOptionFloat, support_object_elevation))/*= 5.0*/

    /////// Following options influence automatic support points placement:
    ((ConfigOptionInt, support_points_density_relative))
    ((ConfigOptionFloat, support_points_minimal_distance))

    // Now for the base pool (pad) /////////////////////////////////////////////

    // Enabling or disabling support creation
    ((ConfigOptionBool,  pad_enable))

    // The thickness of the pad walls
    ((ConfigOptionFloat, pad_wall_thickness))/*= 2*/

    // The height of the pad from the bottom to the top not considering the pit
    ((ConfigOptionFloat, pad_wall_height))/*= 5*/

    // How far should the pad extend around the contained geometry
    ((ConfigOptionFloat, pad_brim_size))

    // The greatest distance where two individual pads are merged into one. The
    // distance is measured roughly from the centroids of the pads.
    ((ConfigOptionFloat, pad_max_merge_distance))/*= 50*/

    // The smoothing radius of the pad edges
    // ((ConfigOptionFloat, pad_edge_radius))/*= 1*/;

    // The slope of the pad wall...
    ((ConfigOptionFloat, pad_wall_slope))

    // /////////////////////////////////////////////////////////////////////////
    // Zero elevation mode parameters:
    //    - The object pad will be derived from the model geometry.
    //    - There will be a gap between the object pad and the generated pad
    //      according to the support_base_safety_distance parameter.
    //    - The two pads will be connected with tiny connector sticks
    // /////////////////////////////////////////////////////////////////////////

    // Disable the elevation (ignore its value) and use the zero elevation mode
    ((ConfigOptionBool, pad_around_object))

    ((ConfigOptionBool, pad_around_object_everywhere))

    // This is the gap between the object bottom and the generated pad
    ((ConfigOptionFloat, pad_object_gap))

    // How far to place the connector sticks on the object pad perimeter
    ((ConfigOptionFloat, pad_object_connector_stride))

    // The width of the connectors sticks
    ((ConfigOptionFloat, pad_object_connector_width))

    // How much should the tiny connectors penetrate into the model body
    ((ConfigOptionFloat, pad_object_connector_penetration))

    // /////////////////////////////////////////////////////////////////////////
    // Model hollowing parameters:
    //   - Models can be hollowed out as part of the SLA print process
    //   - Thickness of the hollowed model walls can be adjusted
    //   -
    //   - Additional holes will be drilled into the hollow model to allow for
    //   - resin removal.
    // /////////////////////////////////////////////////////////////////////////

    ((ConfigOptionBool, hollowing_enable))

    // The minimum thickness of the model walls to maintain. Note that the
    // resulting walls may be thicker due to smoothing out fine cavities where
    // resin could stuck.
    ((ConfigOptionFloat, hollowing_min_thickness))

    // Indirectly controls the voxel size (resolution) used by openvdb
    ((ConfigOptionFloat, hollowing_quality))

    // Indirectly controls the minimum size of created cavities.
    ((ConfigOptionFloat, hollowing_closing_distance))
)

enum SLAMaterialSpeed { slamsSlow, slamsFast };

PRINT_CONFIG_CLASS_DEFINE(
    SLAMaterialConfig,

    ((ConfigOptionFloat,                       initial_layer_height))
    ((ConfigOptionFloat,                       bottle_cost))
    ((ConfigOptionFloat,                       bottle_volume))
    ((ConfigOptionFloat,                       bottle_weight))
    ((ConfigOptionFloat,                       material_density))
    ((ConfigOptionFloat,                       exposure_time))
    ((ConfigOptionFloat,                       initial_exposure_time))
    ((ConfigOptionFloats,                      material_correction))
    ((ConfigOptionFloat,                       material_correction_x))
    ((ConfigOptionFloat,                       material_correction_y))
    ((ConfigOptionFloat,                       material_correction_z))
    ((ConfigOptionEnum<SLAMaterialSpeed>,      material_print_speed))
)

PRINT_CONFIG_CLASS_DEFINE(
    SLAPrinterConfig,

    ((ConfigOptionEnum<PrinterTechnology>,    printer_technology))
    ((ConfigOptionPoints,                     printable_area))
    ((ConfigOptionFloat,                      printable_height))
    ((ConfigOptionFloat,                      display_width))
    ((ConfigOptionFloat,                      display_height))
    ((ConfigOptionInt,                        display_pixels_x))
    ((ConfigOptionInt,                        display_pixels_y))
    ((ConfigOptionEnum<SLADisplayOrientation>,display_orientation))
    ((ConfigOptionBool,                       display_mirror_x))
    ((ConfigOptionBool,                       display_mirror_y))
    ((ConfigOptionFloats,                     relative_correction))
    ((ConfigOptionFloat,                      relative_correction_x))
    ((ConfigOptionFloat,                      relative_correction_y))
    ((ConfigOptionFloat,                      relative_correction_z))
    ((ConfigOptionFloat,                      absolute_correction))
    ((ConfigOptionFloat,                      elefant_foot_compensation))
    ((ConfigOptionFloat,                      elefant_foot_min_width))
    ((ConfigOptionFloat,                      gamma_correction))
    ((ConfigOptionFloat,                      fast_tilt_time))
    ((ConfigOptionFloat,                      slow_tilt_time))
    ((ConfigOptionFloat,                      area_fill))
    ((ConfigOptionFloat,                      min_exposure_time))
    ((ConfigOptionFloat,                      max_exposure_time))
    ((ConfigOptionFloat,                      min_initial_exposure_time))
    ((ConfigOptionFloat,                      max_initial_exposure_time))
)

PRINT_CONFIG_CLASS_DERIVED_DEFINE0(
    SLAFullPrintConfig,
    (SLAPrinterConfig, SLAPrintConfig, SLAPrintObjectConfig, SLAMaterialConfig)
)

#undef STATIC_PRINT_CONFIG_CACHE
#undef STATIC_PRINT_CONFIG_CACHE_BASE
#undef STATIC_PRINT_CONFIG_CACHE_DERIVED
#undef PRINT_CONFIG_CLASS_ELEMENT_DEFINITION
#undef PRINT_CONFIG_CLASS_ELEMENT_EQUAL
#undef PRINT_CONFIG_CLASS_ELEMENT_LOWER
#undef PRINT_CONFIG_CLASS_ELEMENT_HASH
#undef PRINT_CONFIG_CLASS_ELEMENT_INITIALIZATION
#undef PRINT_CONFIG_CLASS_ELEMENT_INITIALIZATION2
#undef PRINT_CONFIG_CLASS_DEFINE
#undef PRINT_CONFIG_CLASS_DERIVED_CLASS_LIST
#undef PRINT_CONFIG_CLASS_DERIVED_CLASS_LIST_ITEM
#undef PRINT_CONFIG_CLASS_DERIVED_DEFINE
#undef PRINT_CONFIG_CLASS_DERIVED_DEFINE0
#undef PRINT_CONFIG_CLASS_DERIVED_DEFINE1
#undef PRINT_CONFIG_CLASS_DERIVED_HASH
#undef PRINT_CONFIG_CLASS_DERIVED_EQUAL
#undef PRINT_CONFIG_CLASS_DERIVED_INITCACHE_ITEM
#undef PRINT_CONFIG_CLASS_DERIVED_INITCACHE
#undef PRINT_CONFIG_CLASS_DERIVED_INITIALIZER
#undef PRINT_CONFIG_CLASS_DERIVED_INITIALIZER_ITEM

class CLIActionsConfigDef : public ConfigDef
{
public:
    CLIActionsConfigDef();
};

class CLITransformConfigDef : public ConfigDef
{
public:
    CLITransformConfigDef();
};

class CLIMiscConfigDef : public ConfigDef
{
public:
    CLIMiscConfigDef();
};

typedef std::string t_custom_gcode_key;
// This map containes list of specific placeholders for each custom G-code, if any exist
const std::map<t_custom_gcode_key, t_config_option_keys>& custom_gcode_specific_placeholders();

// Next classes define placeholders used by GUI::EditGCodeDialog.

class ReadOnlySlicingStatesConfigDef : public ConfigDef
{
public:
    ReadOnlySlicingStatesConfigDef();
};

class ReadWriteSlicingStatesConfigDef : public ConfigDef
{
public:
    ReadWriteSlicingStatesConfigDef();
};

class OtherSlicingStatesConfigDef : public ConfigDef
{
public:
    OtherSlicingStatesConfigDef();
};

class PrintStatisticsConfigDef : public ConfigDef
{
public:
    PrintStatisticsConfigDef();
};

class ObjectsInfoConfigDef : public ConfigDef
{
public:
    ObjectsInfoConfigDef();
};

class DimensionsConfigDef : public ConfigDef
{
public:
    DimensionsConfigDef();
};

class TemperaturesConfigDef : public ConfigDef
{
public:
    TemperaturesConfigDef();
};

class TimestampsConfigDef : public ConfigDef
{
public:
    TimestampsConfigDef();
};

class OtherPresetsConfigDef : public ConfigDef
{
public:
    OtherPresetsConfigDef();
};

// This classes defines all custom G-code specific placeholders.
class CustomGcodeSpecificConfigDef : public ConfigDef
{
public:
    CustomGcodeSpecificConfigDef();
};
extern const CustomGcodeSpecificConfigDef    custom_gcode_specific_config_def;

// This class defines the command line options representing actions.
extern const CLIActionsConfigDef    cli_actions_config_def;

// This class defines the command line options representing transforms.
extern const CLITransformConfigDef  cli_transform_config_def;

// This class defines all command line options that are not actions or transforms.
extern const CLIMiscConfigDef       cli_misc_config_def;

class DynamicPrintAndCLIConfig : public DynamicPrintConfig
{
public:
    DynamicPrintAndCLIConfig() {}
    DynamicPrintAndCLIConfig(const DynamicPrintAndCLIConfig &other) : DynamicPrintConfig(other) {}

    // Overrides ConfigBase::def(). Static configuration definition. Any value stored into this ConfigBase shall have its definition here.
    const ConfigDef*        def() const override { return &s_def; }

    // Verify whether the opt_key has not been obsoleted or renamed.
    // Both opt_key and value may be modified by handle_legacy().
    // If the opt_key is no more valid in this version of Slic3r, opt_key is cleared by handle_legacy().
    // handle_legacy() is called internally by set_deserialize().
    void                    handle_legacy(t_config_option_key &opt_key, std::string &value) const override;

private:
    class PrintAndCLIConfigDef : public ConfigDef
    {
    public:
        PrintAndCLIConfigDef() {
            this->options.insert(print_config_def.options.begin(), print_config_def.options.end());
            this->options.insert(cli_actions_config_def.options.begin(), cli_actions_config_def.options.end());
            this->options.insert(cli_transform_config_def.options.begin(), cli_transform_config_def.options.end());
            this->options.insert(cli_misc_config_def.options.begin(), cli_misc_config_def.options.end());
            for (const auto &kvp : this->options)
                this->by_serialization_key_ordinal[kvp.second.serialization_key_ordinal] = &kvp.second;
        }
        // Do not release the default values, they are handled by print_config_def & cli_actions_config_def / cli_transform_config_def / cli_misc_config_def.
        ~PrintAndCLIConfigDef() { this->options.clear(); }
    };
    static PrintAndCLIConfigDef s_def;
};

bool is_XL_printer(const DynamicPrintConfig &cfg);
bool is_XL_printer(const PrintConfig &cfg);

Points get_bed_shape(const DynamicPrintConfig &cfg);
Points get_bed_shape(const PrintConfig &cfg);
Points get_bed_shape(const SLAPrinterConfig &cfg);
Slic3r::Polygons get_bed_excluded_area(const PrintConfig& cfg);
Slic3r::Polygon get_bed_shape_with_excluded_area(const PrintConfig& cfg);
bool has_skirt(const DynamicPrintConfig& cfg);
float get_real_skirt_dist(const DynamicPrintConfig& cfg);

// ModelConfig is a wrapper around DynamicPrintConfig with an addition of a timestamp.
// Each change of ModelConfig is tracked by assigning a new timestamp from a global counter.
// The counter is used for faster synchronization of the background slicing thread
// with the front end by skipping synchronization of equal config dictionaries.
// The global counter is also used for avoiding unnecessary serialization of config
// dictionaries when taking an Undo snapshot.
//
// The global counter is NOT thread safe, therefore it is recommended to use ModelConfig from
// the main thread only.
//
// As there is a global counter and it is being increased with each change to any ModelConfig,
// if two ModelConfig dictionaries differ, they should differ with their timestamp as well.
// Therefore copying the ModelConfig including its timestamp is safe as there is no harm
// in having multiple ModelConfig with equal timestamps as long as their dictionaries are equal.
//
// The timestamp is used by the Undo/Redo stack. As zero timestamp means invalid timestamp
// to the Undo/Redo stack (zero timestamp means the Undo/Redo stack needs to serialize and
// compare serialized data for differences), zero timestamp shall never be used.
// Timestamp==1 shall only be used for empty dictionaries.
class ModelConfig
{
public:
    // Following method clears the config and increases its timestamp, so the deleted
    // state is considered changed from perspective of the undo/redo stack.
    void         reset() { m_data.clear(); touch(); }

    void         assign_config(const ModelConfig &rhs) {
        if (m_timestamp != rhs.m_timestamp) {
            m_data      = rhs.m_data;
            m_timestamp = rhs.m_timestamp;
        }
    }
    void         assign_config(ModelConfig &&rhs) {
        if (m_timestamp != rhs.m_timestamp) {
            m_data      = std::move(rhs.m_data);
            m_timestamp = rhs.m_timestamp;
            rhs.reset();
        }
    }

    // Modification of the ModelConfig is not thread safe due to the global timestamp counter!
    // Don't call modification methods from the back-end!
    // Assign methods don't assign if src==dst to not having to bump the timestamp in case they are equal.
    void         assign_config(const DynamicPrintConfig &rhs)  { if (m_data != rhs) { m_data = rhs; this->touch(); } }
    void         assign_config(DynamicPrintConfig &&rhs)       { if (m_data != rhs) { m_data = std::move(rhs); this->touch(); } }
    void         apply(const ModelConfig &other, bool ignore_nonexistent = false) { this->apply(other.get(), ignore_nonexistent); }
    void         apply(const ConfigBase &other, bool ignore_nonexistent = false) { m_data.apply_only(other, other.keys(), ignore_nonexistent); this->touch(); }
    void         apply_only(const ModelConfig &other, const t_config_option_keys &keys, bool ignore_nonexistent = false) { this->apply_only(other.get(), keys, ignore_nonexistent); }
    void         apply_only(const ConfigBase &other, const t_config_option_keys &keys, bool ignore_nonexistent = false) { m_data.apply_only(other, keys, ignore_nonexistent); this->touch(); }
    bool         set_key_value(const std::string &opt_key, ConfigOption *opt) { bool out = m_data.set_key_value(opt_key, opt); this->touch(); return out; }
    template<typename T>
    void         set(const std::string &opt_key, T value) { m_data.set(opt_key, value, true); this->touch(); }
    void         set_deserialize(const t_config_option_key &opt_key, const std::string &str, ConfigSubstitutionContext &substitution_context, bool append = false)
        { m_data.set_deserialize(opt_key, str, substitution_context, append); this->touch(); }
    bool         erase(const t_config_option_key &opt_key) { bool out = m_data.erase(opt_key); if (out) this->touch(); return out; }

    // Getters are thread safe.
    // The following implicit conversion breaks the Cereal serialization.
//    operator const DynamicPrintConfig&() const throw() { return this->get(); }
    const DynamicPrintConfig&   get() const throw() { return m_data; }
    bool                        empty() const throw() { return m_data.empty(); }
    size_t                      size() const throw() { return m_data.size(); }
    auto                        cbegin() const { return m_data.cbegin(); }
    auto                        cend() const { return m_data.cend(); }
    t_config_option_keys        keys() const { return m_data.keys(); }
    bool                        has(const t_config_option_key &opt_key) const { return m_data.has(opt_key); }
    const ConfigOption*         option(const t_config_option_key &opt_key) const { return m_data.option(opt_key); }
    int                         opt_int(const t_config_option_key &opt_key) const { return m_data.opt_int(opt_key); }
    int                         extruder() const { return opt_int("extruder"); }
    double opt_float(const t_config_option_key &opt_key) const {
      return m_data.opt_float(opt_key);
    }
    double get_abs_value(const t_config_option_key &opt_key) const {
      return m_data.get_abs_value(opt_key);
    }
    std::string                 opt_serialize(const t_config_option_key &opt_key) const { return m_data.opt_serialize(opt_key); }

    // Return an optional timestamp of this object.
    // If the timestamp returned is non-zero, then the serialization framework will
    // only save this object on the Undo/Redo stack if the timestamp is different
    // from the timestmap of the object at the top of the Undo / Redo stack.
    virtual uint64_t    timestamp() const throw() { return m_timestamp; }
    bool                timestamp_matches(const ModelConfig &rhs) const throw() { return m_timestamp == rhs.m_timestamp; }
    // Not thread safe! Should not be called from other than the main thread!
    void                touch() { m_timestamp = ++ s_last_timestamp; }

private:
    friend class cereal::access;
    template<class Archive> void serialize(Archive& ar) { ar(m_timestamp); ar(m_data); }

    uint64_t                    m_timestamp { 1 };
    DynamicPrintConfig          m_data;

    static uint64_t             s_last_timestamp;
};

} // namespace Slic3r

// Serialization through the Cereal library
namespace cereal {
    // Let cereal know that there are load / save non-member functions declared for DynamicPrintConfig, ignore serialize / load / save from parent class DynamicConfig.
    template <class Archive> struct specialize<Archive, Slic3r::DynamicPrintConfig, cereal::specialization::non_member_load_save> {};

    template<class Archive> void load(Archive& archive, Slic3r::DynamicPrintConfig &config)
    {
        size_t cnt;
        archive(cnt);
        config.clear();
        for (size_t i = 0; i < cnt; ++ i) {
            size_t serialization_key_ordinal;
            archive(serialization_key_ordinal);
            assert(serialization_key_ordinal > 0);
            auto it = Slic3r::print_config_def.by_serialization_key_ordinal.find(serialization_key_ordinal);
            assert(it != Slic3r::print_config_def.by_serialization_key_ordinal.end());
            config.set_key_value(it->second->opt_key, it->second->load_option_from_archive(archive));
        }
    }

    template<class Archive> void save(Archive& archive, const Slic3r::DynamicPrintConfig &config)
    {
        size_t cnt = config.size();
        archive(cnt);
        for (auto it = config.cbegin(); it != config.cend(); ++it) {
            const Slic3r::ConfigOptionDef* optdef = Slic3r::print_config_def.get(it->first);
            assert(optdef != nullptr);
            assert(optdef->serialization_key_ordinal > 0);
            archive(optdef->serialization_key_ordinal);
            optdef->save_option_to_archive(archive, it->second.get());
        }
    }
}

#endif
