#include "PrintConfig.hpp"
#include "ProjectSchemaVersion.hpp"
#include "ClipperUtils.hpp"
#include "Config.hpp"
#include "format.hpp"

#include "GCode/Thumbnails.hpp"
#include <set>
#include <boost/algorithm/string/case_conv.hpp>
#include <boost/format.hpp>
#include <boost/lexical_cast.hpp>
#include <boost/log/trivial.hpp>

namespace {
std::set<std::string> SplitStringAndRemoveDuplicateElement(const std::string &str, const std::string &separator)
{
    std::set<std::string> result;
    if (str.empty()) return result;

    std::string strs = str + separator;
    size_t      pos;
    size_t      size = strs.size();

    for (int i = 0; i < size; ++i) {
        pos = strs.find(separator, i);
        if (pos < size) {
            std::string sub_str = strs.substr(i, pos - i);
            result.insert(sub_str);
            i = pos + separator.size() - 1;
        }
    }

    return result;
}

void ReplaceString(std::string &resource_str, const std::string &old_str, const std::string &new_str)
{
    std::string::size_type pos = 0;
    while ((pos = resource_str.find(old_str, pos)) != std::string::npos) {
        resource_str.replace(pos, old_str.length(), new_str);
        pos += new_str.length(); //advance position to continue after replacement
    }
}
}

namespace Slic3r {

//! macro used to mark string used at localization,
//! return same string
#define L(s) (s)
#define _(s) Slic3r::I18N::translate(s)

static t_config_enum_names enum_names_from_keys_map(const t_config_enum_values &enum_keys_map)
{
    t_config_enum_names names;
    int cnt = 0;
    for (const auto& kvp : enum_keys_map)
        cnt = std::max(cnt, kvp.second);
    cnt += 1;
    names.assign(cnt, "");
    for (const auto& kvp : enum_keys_map)
        names[kvp.second] = kvp.first;
    return names;
}

#define CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(NAME) \
    static t_config_enum_names s_keys_names_##NAME = enum_names_from_keys_map(s_keys_map_##NAME); \
    template<> const t_config_enum_values& ConfigOptionEnum<NAME>::get_enum_values() { return s_keys_map_##NAME; } \
    template<> const t_config_enum_names& ConfigOptionEnum<NAME>::get_enum_names() { return s_keys_names_##NAME; }

static t_config_enum_values s_keys_map_PrinterTechnology {
    { "FFF",            ptFFF },
    { "SLA",            ptSLA }
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(PrinterTechnology)

static t_config_enum_values s_keys_map_PrintHostType {
    { "prusalink",      htPrusaLink },
    { "prusaconnect",   htPrusaConnect },
    { "octoprint",      htOctoPrint },
    { "crealityprint",  htCrealityPrint },
    { "duet",           htDuet },
    { "flashair",       htFlashAir },
    { "astrobox",       htAstroBox },
    { "repetier",       htRepetier },
    { "mks",            htMKS },
    { "esp3d",          htESP3D },
    { "obico",          htObico },
    { "flashforge",     htFlashforge },
    { "simplyprint",    htSimplyPrint },
    { "elegoolink",     htElegooLink }
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(PrintHostType)

static t_config_enum_values s_keys_map_AuthorizationType {
    { "key",            atKeyPassword },
    { "user",           atUserPassword }
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(AuthorizationType)

static t_config_enum_values s_keys_map_GCodeFlavor {
    { "marlin",         gcfMarlinLegacy },
    { "reprap",         gcfRepRapSprinter },
    { "reprapfirmware", gcfRepRapFirmware },
    { "repetier",       gcfRepetier },
    { "teacup",         gcfTeacup },
    { "makerware",      gcfMakerWare },
    { "marlin2",        gcfMarlinFirmware },
    { "sailfish",       gcfSailfish },
    { "klipper",        gcfKlipper },
    { "smoothie",       gcfSmoothie },
    { "mach3",          gcfMach3 },
    { "machinekit",     gcfMachinekit },
    { "no-extrusion",   gcfNoExtrusion }
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(GCodeFlavor)

static t_config_enum_values s_keys_map_FuzzySkinType {
    { "none",           int(FuzzySkinType::None) },
    { "external",       int(FuzzySkinType::External) },
    { "all",            int(FuzzySkinType::All) },
    { "allwalls",       int(FuzzySkinType::AllWalls)}
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(FuzzySkinType)

static t_config_enum_values s_keys_map_NoiseType {
    { "classic",        int(NoiseType::Classic) },
    { "perlin",         int(NoiseType::Perlin) },
    { "billow",         int(NoiseType::Billow) },
    { "ridgedmulti",    int(NoiseType::RidgedMulti) },
    { "voronoi",        int(NoiseType::Voronoi) }
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(NoiseType)

static t_config_enum_values s_keys_map_FuzzySkinMode {
    { "displacement",   int(FuzzySkinMode::Displacement) },
    { "extrusion",      int(FuzzySkinMode::Extrusion) },
    { "combined",       int(FuzzySkinMode::Combined)}
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(FuzzySkinMode)

// NEOTKO_TEXTUREBUMP_TAG — kept as its own enum family, not reused from FuzzySkinType/Mode.
static t_config_enum_values s_keys_map_TextureBumpType {
    { "none",           int(TextureBumpType::None) },
    { "external",       int(TextureBumpType::External) },
    { "all",            int(TextureBumpType::All) },
    { "allwalls",       int(TextureBumpType::AllWalls)}
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(TextureBumpType)

static t_config_enum_values s_keys_map_TextureProjectionMode {
    { "planar",         int(TextureProjectionMode::Planar) },
    { "cylindrical",    int(TextureProjectionMode::Cylindrical) },
    { "spherical",      int(TextureProjectionMode::Spherical) },
    { "cubic",          int(TextureProjectionMode::Cubic) }
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(TextureProjectionMode)

static t_config_enum_values s_keys_map_TextureProjectionAxis {
    { "x",              int(TextureProjectionAxis::X) },
    { "y",              int(TextureProjectionAxis::Y) },
    { "z",              int(TextureProjectionAxis::Z) }
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(TextureProjectionAxis)

// NEOTKO_NEOSTITCH_TAG — kept as its own enum family, not reused from FuzzySkinType/TextureBumpType.
static t_config_enum_values s_keys_map_NeoStitchTarget {
    { "disabled",   int(NeoStitchTarget::Disabled) },
    { "outermost",  int(NeoStitchTarget::Outermost) },
    { "second",     int(NeoStitchTarget::SecondWall) },
    { "third",      int(NeoStitchTarget::ThirdWall) },
    { "innermost",  int(NeoStitchTarget::Innermost) }
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(NeoStitchTarget)

// NEOTKO_NEOWEAVING_TAG_START — Neoweaving enum maps
static t_config_enum_values s_keys_map_NeoweaveMode {
    { "wave",   int(NeoweaveMode::Wave)   },
    { "linear", int(NeoweaveMode::Linear) }
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(NeoweaveMode)

static t_config_enum_values s_keys_map_NeoweaveFilter {
    { "all",      int(NeoweaveFilter::All)     },
    { "top_only", int(NeoweaveFilter::TopOnly) }
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(NeoweaveFilter)

// NEOTKO_NEOWEAVING_PORT_TAG — WAVESUPPORT_PLAN.md Fase 1
static t_config_enum_values s_keys_map_InfillNeoweaveOverride {
    { "inherit", int(InfillNeoweaveOverride::Inherit) },
    { "enable",  int(InfillNeoweaveOverride::Enable)  },
    { "disable", int(InfillNeoweaveOverride::Disable) }
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(InfillNeoweaveOverride)
// NEOTKO_NEOWEAVING_TAG_END

static t_config_enum_values s_keys_map_InfillPattern {
    { "monotonic", ipMonotonic },
    { "monotonicline", ipMonotonicLine },
    { "rectilinear", ipRectilinear },
    { "alignedrectilinear", ipAlignedRectilinear },
    { "zigzag", ipZigZag },
    { "crosszag", ipCrossZag },
    { "lockedzag", ipLockedZag },
    { "line", ipLine },
    { "grid", ipGrid },
    { "triangles", ipTriangles },
    { "tri-hexagon", ipStars },
    { "cubic", ipCubic },
    { "adaptivecubic", ipAdaptiveCubic },
    { "quartercubic", ipQuarterCubic },
    { "supportcubic", ipSupportCubic },
    { "lightning", ipLightning },
    { "honeycomb", ipHoneycomb },
    { "3dhoneycomb", ip3DHoneycomb },
    { "lateral-honeycomb", ipLateralHoneycomb },
    { "lateral-lattice", ipLateralLattice },
    { "crosshatch", ipCrossHatch },
    { "tpmsd", ipTpmsD },
    { "tpmsfk", ipTpmsFK },
    { "gyroid", ipGyroid },
    { "concentric", ipConcentric },
    { "hilbertcurve", ipHilbertCurve },
    { "archimedeanchords", ipArchimedeanChords },
    { "octagramspiral", ipOctagramSpiral }
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(InfillPattern)

static t_config_enum_values s_keys_map_IroningType {
    { "no ironing",     int(IroningType::NoIroning) },
    { "top",            int(IroningType::TopSurfaces) },
    { "topmost",        int(IroningType::TopmostOnly) },
    { "solid",          int(IroningType::AllSolid) }
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(IroningType)

//BBS
static t_config_enum_values s_keys_map_WallInfillOrder {
    { "inner wall/outer wall/infill",     int(WallInfillOrder::InnerOuterInfill) },
    { "outer wall/inner wall/infill",     int(WallInfillOrder::OuterInnerInfill) },
    { "inner-outer-inner wall/infill",     int(WallInfillOrder::InnerOuterInnerInfill) },
    { "infill/inner wall/outer wall",     int(WallInfillOrder::InfillInnerOuter) },
    { "infill/outer wall/inner wall",     int(WallInfillOrder::InfillOuterInner) },
    { "inner-outer-inner wall/infill",     int(WallInfillOrder::InnerOuterInnerInfill)}
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(WallInfillOrder)

//BBS
static t_config_enum_values s_keys_map_WallSequence {
    { "inner wall/outer wall",     int(WallSequence::InnerOuter) },
    { "outer wall/inner wall",     int(WallSequence::OuterInner) },
    { "inner-outer-inner wall",    int(WallSequence::InnerOuterInner)}

};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(WallSequence)

//Orca
static t_config_enum_values s_keys_map_WallDirection{
    { "auto", int(WallDirection::Auto) },
    { "ccw",  int(WallDirection::CounterClockwise) },
    { "cw",   int(WallDirection::Clockwise)},
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(WallDirection)

//BBS
static t_config_enum_values s_keys_map_PrintSequence {
    { "by layer",     int(PrintSequence::ByLayer) },
    { "by object",    int(PrintSequence::ByObject) }
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(PrintSequence)

static t_config_enum_values s_keys_map_PrintOrder{
    { "default",     int(PrintOrder::Default) },
    { "as_obj_list", int(PrintOrder::AsObjectList)},
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(PrintOrder)

static t_config_enum_values s_keys_map_SlicingMode {
    { "regular",        int(SlicingMode::Regular) },
    { "even_odd",       int(SlicingMode::EvenOdd) },
    { "close_holes",    int(SlicingMode::CloseHoles) }
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(SlicingMode)

static t_config_enum_values s_keys_map_SupportMaterialPattern {
    { "rectilinear",        smpRectilinear },
    { "rectilinear-grid",   smpRectilinearGrid },
    { "honeycomb",          smpHoneycomb },
    { "lightning",          smpLightning },
    { "default",            smpDefault},
    { "hollow",               smpNone},
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(SupportMaterialPattern)

static t_config_enum_values s_keys_map_SupportMaterialStyle {
    { "default",        smsDefault },
    { "grid",           smsGrid },
    { "snug",           smsSnug },
    { "tree_slim",      smsTreeSlim },
    { "tree_strong",    smsTreeStrong },
    { "tree_hybrid",    smsTreeHybrid },
    { "organic",        smsTreeOrganic }
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(SupportMaterialStyle)

static t_config_enum_values s_keys_map_SupportMaterialInterfacePattern {
    { "auto",           smipAuto },
    { "rectilinear",    smipRectilinear },
    { "concentric",     smipConcentric },
    { "rectilinear_interlaced", smipRectilinearInterlaced},
    { "grid",           smipGrid },
    { "wave",           smipWave } // NEOTKO_WAVESUPPORT_TAG_UI — Fase 4b
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(SupportMaterialInterfacePattern)

// NEOTKO_WAVESUPPORT_TAG_VARIANTS — Fase 4d
static t_config_enum_values s_keys_map_SupportMaterialWaveRoofPattern {
    { "concentric", smwrpConcentric },
    { "wave",       smwrpWave }
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(SupportMaterialWaveRoofPattern)
static t_config_enum_values s_keys_map_SupportMaterialWaveRoofOrder {
    { "smart",     smwroSmart },
    { "zigzag",    smwroZigZag },
    { "monotonic", smwroMonotonic }
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(SupportMaterialWaveRoofOrder)

static t_config_enum_values s_keys_map_SupportType{
    { "normal(auto)",   stNormalAuto },
    { "tree(auto)", stTreeAuto },
    { "normal(manual)", stNormal },
    { "tree(manual)", stTree },
    { "neowave", stWaveSupport } // NEOTKO_WAVESUPPORT_TAG — WAVESUPPORT_PLAN.md Fase 2 (revised)
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(SupportType)

static t_config_enum_values s_keys_map_SeamPosition {
    { "nearest",        spNearest },
    { "aligned",        spAligned },
    { "aligned_back",   spAlignedBack },
    { "back",           spRear },
    { "random",         spRandom }
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(SeamPosition)

// Orca
static t_config_enum_values s_keys_map_SeamScarfType{
    { "none",           int(SeamScarfType::None) },
    { "external",       int(SeamScarfType::External) },
    { "all",            int(SeamScarfType::All) },
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(SeamScarfType)

// Orca
static t_config_enum_values s_keys_map_EnsureVerticalShellThickness{
    { "none",           int(EnsureVerticalShellThickness::evstNone) },
    { "ensure_critical_only",         int(EnsureVerticalShellThickness::evstCriticalOnly) },
    { "ensure_moderate",            int(EnsureVerticalShellThickness::evstModerate) },
    { "ensure_all",         int(EnsureVerticalShellThickness::evstAll) },
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(EnsureVerticalShellThickness)

// Orca
static t_config_enum_values s_keys_map_InternalBridgeFilter {
    { "disabled",        ibfDisabled },
    { "limited",        ibfLimited },
    { "nofilter",           ibfNofilter },
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(InternalBridgeFilter)

static t_config_enum_values s_keys_map_EnableExtraBridgeLayer {
    { "disabled",        eblDisabled },
    { "external_bridge_only",        eblExternalBridgeOnly },
    { "internal_bridge_only",        eblInternalBridgeOnly },
    { "apply_to_all",           eblApplyToAll },
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(EnableExtraBridgeLayer)

// Orca
static t_config_enum_values s_keys_map_GapFillTarget {
    { "everywhere",        gftEverywhere },
    { "topbottom",        gftTopBottom },
    { "nowhere",           gftNowhere },
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(GapFillTarget)

static const t_config_enum_values s_keys_map_SLADisplayOrientation = {
    { "landscape",      sladoLandscape},
    { "portrait",       sladoPortrait}
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(SLADisplayOrientation)

static const t_config_enum_values s_keys_map_SLAPillarConnectionMode = {
    {"zigzag",          slapcmZigZag},
    {"cross",           slapcmCross},
    {"dynamic",         slapcmDynamic}
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(SLAPillarConnectionMode)

static const t_config_enum_values s_keys_map_SLAMaterialSpeed = {
    {"slow", slamsSlow},
    {"fast", slamsFast}
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(SLAMaterialSpeed);

static const t_config_enum_values s_keys_map_BrimType = {
    {"no_brim",         btNoBrim},
    {"outer_only",      btOuterOnly},
    {"inner_only",      btInnerOnly},
    {"outer_and_inner", btOuterAndInner},
    {"auto_brim", btAutoBrim},  // BBS
    {"brim_ears", btEar},     // Orca
    {"painted", btPainted},  // BBS
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(BrimType)

// using 0,1 to compatible with old files
static const t_config_enum_values s_keys_map_TimelapseType = {
    {"0",       tlTraditional},
    {"1",       tlSmooth}
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(TimelapseType)

static const t_config_enum_values s_keys_map_SkirtType = {
    { "combined", stCombined },
    { "perobject", stPerObject }
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(SkirtType)

static const t_config_enum_values s_keys_map_DraftShield = {
    { "disabled", dsDisabled },
    { "enabled",  dsEnabled  }
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(DraftShield)

static const t_config_enum_values s_keys_map_ForwardCompatibilitySubstitutionRule = {
    { "disable",        ForwardCompatibilitySubstitutionRule::Disable },
    { "enable",         ForwardCompatibilitySubstitutionRule::Enable },
    { "enable_silent",  ForwardCompatibilitySubstitutionRule::EnableSilent }
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(ForwardCompatibilitySubstitutionRule)

static const t_config_enum_values s_keys_map_OverhangFanThreshold = {
    { "0%",         Overhang_threshold_none },
    { "10%",        Overhang_threshold_1_4  },
    { "25%",        Overhang_threshold_2_4  },
    { "50%",        Overhang_threshold_3_4  },
    { "75%",        Overhang_threshold_4_4  },
    { "95%",        Overhang_threshold_bridge  }
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(OverhangFanThreshold)

// BBS
static const t_config_enum_values s_keys_map_BedType = {
    { "Default Plate",      btDefault },
    { "Supertack Plate",    btSuperTack },
    { "Cool Plate",         btPC },
    { "Engineering Plate",  btEP  },
    { "High Temp Plate",    btPEI  },
    { "Textured PEI Plate", btPTE },
    { "Textured Cool Plate", btPCT },
    // Canonical name for btGESP (UI: "Graphic Effect Plate"). Keep legacy string so old projects/3MF still deserialize.
    { "Graphic Effect Plate", btGESP },
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(BedType)

namespace {
// Two keys map to btGESP; enum_names_from_keys_map assigns the lexicographically last key to names[btGESP].
// Force the canonical string used by serialize() / 3MF export.
struct BedTypeGespCanonicalSerializeName
{
    BedTypeGespCanonicalSerializeName()
    {
        if (s_keys_names_BedType.size() > size_t(btGESP))
            s_keys_names_BedType[size_t(btGESP)] = "Graphic Effect Plate";
    }
} s_bed_type_gesp_canonical_serialize_name;
} // namespace

// BBS
static const t_config_enum_values s_keys_map_LayerSeq = {
    { "Auto",              flsAuto },
    { "Customize",         flsCustomize },
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(LayerSeq)

static t_config_enum_values s_keys_map_NozzleType {
    { "undefine",       int(NozzleType::ntUndefine) },
    { "hardened_steel", int(NozzleType::ntHardenedSteel) },
    { "stainless_steel",int(NozzleType::ntStainlessSteel) },
    { "brass",          int(NozzleType::ntBrass) }
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(NozzleType)

static t_config_enum_values s_keys_map_PrinterStructure {
    {"undefine",        int(PrinterStructure::psUndefine)},
    {"corexy",          int(PrinterStructure::psCoreXY)},
    {"i3",              int(PrinterStructure::psI3)},
    {"hbot",            int(PrinterStructure::psHbot)},
    {"delta",           int(PrinterStructure::psDelta)}
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(PrinterStructure)

static t_config_enum_values s_keys_map_PerimeterGeneratorType{
    { "classic", int(PerimeterGeneratorType::Classic) },
    { "arachne", int(PerimeterGeneratorType::Arachne) },
    { "neoarachne", int(PerimeterGeneratorType::NeoArachne) }, // NEOTKO_NEOARACHNE_TAG Inc0 (port s134)
    // NEOTKO_NEOSTROKE_TAG s332 — NeoStroke deja de ser un ajuste escondido dentro de NeoArachne y
    // pasa a ser un generador propio. 🚨 La ruta vieja (neoarachne + inner_walls = neostroke) sigue
    // viva y NO se migra: los dos caminos llevan al mismo motor. Migrar en silencio un perfil ya
    // guardado es justo lo que costó una sesión en el retiro del `mode 3`.
    { "neostroke",  int(PerimeterGeneratorType::NeoStroke) }
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(PerimeterGeneratorType)

// NEOTKO_NEOARACHNE_TAG Inc1 (port s134) — per-feature wall source enum keys.
static t_config_enum_values s_keys_map_NeoArachneWallSource{
    { "classic",            int(NeoArachneWallSource::Classic)           },
    { "arachne_stock",      int(NeoArachneWallSource::ArachneStock)      },
    { "arachne_neotkoedge", int(NeoArachneWallSource::ArachneNeotkoEdge) },
    { "off",                int(NeoArachneWallSource::Off)               },
    { "neostroke",          int(NeoArachneWallSource::NeoStroke)         }   // NEOTKO_NEOSTROKE_TAG C1 (s325)
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(NeoArachneWallSource)

// NEOTKO_NEOSTROKE_TAG s335 — aquí vivía el mapa de claves de `NeoStrokePerimeter` y, dentro de un
// `namespace { ... }` anónimo, el truco que forzaba los nombres canónicos de serialización de ese
// enum. Se fue entero con NeoWall, y con él la apertura del namespace anónimo (su `} // namespace`
// se quedó huérfano y cerraba `namespace Slic3r` mil líneas antes de tiempo).

static const t_config_enum_values s_keys_map_ZHopType = {
    { "Auto Lift",          zhtAuto },
    { "Normal Lift",        zhtNormal },
    { "Slope Lift",         zhtSlope },
    { "Spiral Lift",        zhtSpiral }
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(ZHopType)

static const t_config_enum_values s_keys_map_RetractLiftEnforceType = {
    {"All Surfaces",        rletAllSurfaces},
    {"Top Only",         rletTopOnly},
    {"Bottom Only",      rletBottomOnly},
    {"Top and Bottom",      rletTopAndBottom}
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(RetractLiftEnforceType)

static const t_config_enum_values  s_keys_map_GCodeThumbnailsFormat = {
    { "PNG", int(GCodeThumbnailsFormat::PNG) },
    { "JPG", int(GCodeThumbnailsFormat::JPG) },
    { "QOI", int(GCodeThumbnailsFormat::QOI) },
    { "BTT_TFT", int(GCodeThumbnailsFormat::BTT_TFT) },
    { "COLPIC", int(GCodeThumbnailsFormat::ColPic) }
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(GCodeThumbnailsFormat)

static const t_config_enum_values s_keys_map_CounterboreHoleBridgingOption{
    { "none", chbNone },
    { "partiallybridge", chbBridges },
    { "sacrificiallayer", chbFilled },
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(CounterboreHoleBridgingOption)

static const t_config_enum_values s_keys_map_WipeTowerWallType{
    {"rectangle", wtwRectangle},
    {"cone", wtwCone},
    {"rib", wtwRib},
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(WipeTowerWallType)

// NEOTKO_NEOTOWER_TAG_START s104 — tower type enum
static const t_config_enum_values s_keys_map_NeoTowerType{
    {"classic", nttClassic},
    {"neotower", nttNeoTower},
    NEOTKO_PRIVATE_TOWER_TYPE_KEY
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(NeoTowerType)
// NEOTKO_NEOTOWER_TAG_END
// Snapmaker: flow-variant
static const t_config_enum_values s_keys_map_FilamentVolumeType = {
    { FLOW_MODE_STANDARD,   fvtStandard },
    { FLOW_MODE_HIGH_FLOW,  fvtHighFlow },
};
CONFIG_OPTION_ENUM_DEFINE_STATIC_MAPS(FilamentVolumeType)

static void assign_printer_technology_to_unknown(t_optiondef_map &options, PrinterTechnology printer_technology)
{
    for (std::pair<const t_config_option_key, ConfigOptionDef> &kvp : options)
        if (kvp.second.printer_technology == ptUnknown)
            kvp.second.printer_technology = printer_technology;
}

PrintConfigDef::PrintConfigDef()
{
    this->init_common_params();
    assign_printer_technology_to_unknown(this->options, ptAny);
    this->init_fff_params();
    this->init_extruder_option_keys();
    assign_printer_technology_to_unknown(this->options, ptFFF);
    this->init_sla_params();
    assign_printer_technology_to_unknown(this->options, ptSLA);
}

void PrintConfigDef::init_common_params()
{
    ConfigOptionDef* def;

    def = this->add("printer_technology", coEnum);
    def->label = L("Printer technology");
    //def->tooltip = L("Printer technology.");
    def->enum_keys_map = &ConfigOptionEnum<PrinterTechnology>::get_enum_values();
    def->enum_values.push_back("FFF");
    def->enum_values.push_back("SLA");
    def->set_default_value(new ConfigOptionEnum<PrinterTechnology>(ptFFF));

    def = this->add("printable_area", coPoints);
    def->label = L("Printable area");
    //BBS
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionPoints{ Vec2d(0, 0), Vec2d(200, 0), Vec2d(200, 200), Vec2d(0, 200) });

    //BBS: add "bed_exclude_area"
    def = this->add("bed_exclude_area", coPoints);
    def->label = L("Bed exclude area");
    def->tooltip = L("Unprintable area in XY plane. For example, X1 Series printers use the front left corner to cut filament during filament change. "
        "The area is expressed as polygon by points in following format: \"XxY, XxY, ...\"");
    def->mode = comAdvanced;
    def->gui_type = ConfigOptionDef::GUIType::one_string;
    def->set_default_value(new ConfigOptionPoints{ Vec2d(0, 0) });

    def = this->add("bed_custom_texture", coString);
    def->label = L("Bed custom texture");
    def->mode = comAdvanced;
    def->gui_type = ConfigOptionDef::GUIType::one_string;
    def->set_default_value(new ConfigOptionString());

    def = this->add("bed_custom_model", coString);
    def->label = L("Bed custom model");
    def->mode = comAdvanced;
    def->gui_type = ConfigOptionDef::GUIType::one_string;
    def->set_default_value(new ConfigOptionString());

    def = this->add("elefant_foot_compensation", coFloat);
    def->label = L("Elephant foot compensation");
    def->category = L("Quality");
    def->tooltip = L("Shrinks the initial layer on build plate to compensate for elephant foot effect.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.));

    def           = this->add("elefant_foot_compensation_layers", coInt);
    def->label    = L("Elephant foot compensation layers");
    def->category = L("Quality");
    def->tooltip  = L("The number of layers on which the elephant foot compensation will be active. "
                       "The first layer will be shrunk by the elephant foot compensation value, then "
                       "the next layers will be linearly shrunk less, up to the layer indicated by this value.");
    def->sidetext = L("layers");
    def->min      = 1;
    def->mode     = comAdvanced;
    def->set_default_value(new ConfigOptionInt(1));	

    def = this->add("layer_height", coFloat);
    def->label = L("Layer height");
    def->category = L("Quality");
    def->tooltip = L("Slicing height for each layer. Smaller layer height means more accurate and more printing time.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min = 0;
    def->set_default_value(new ConfigOptionFloat(0.2));

    def = this->add("printable_height", coFloat);
    def->label = L("Printable height");
    def->tooltip = L("Maximum printable height which is limited by mechanism of printer.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min = 0;
    def->max = 214700;
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionFloat(100.0));

    def = this->add("preferred_orientation", coFloat);
    def->label = L("Preferred orientation");
    def->tooltip = L("Automatically orient stls on the Z axis upon initial import.");
    def->sidetext = "°";	// degrees, don't need translation
    def->max = 360;
    def->min = -360;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.0));

    // Options used by physical printers

    def = this->add("preset_names", coStrings);
    def->label = L("Printer preset names");
    //def->tooltip = L("Names of presets related to the physical printer.");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionStrings());

    def = this->add("bbl_use_printhost", coBool);
    def->label = L("Use 3rd-party print host");
    def->tooltip = L("Allow controlling BambuLab's printer through 3rd party print hosts.");
    def->mode = comAdvanced;
    def->cli = ConfigOptionDef::nocli;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("print_host", coString);
    def->label = L("Hostname, IP or URL");
    def->tooltip = L("Snapmaker Orca can upload G-code files to a printer host. This field should contain "
        "the hostname, IP address or URL of the printer host instance. "
        "Print host behind HAProxy with basic auth enabled can be accessed by putting the user name and password into the URL "
        "in the following format: https://username:password@your-octopi-address/");
    def->mode = comAdvanced;
    def->cli = ConfigOptionDef::nocli;
    def->set_default_value(new ConfigOptionString());

    def = this->add("print_host_webui", coString);
    def->label = L("Device UI");
    def->tooltip = L("Specify the URL of your device user interface if it's not same as print_host.");
    def->mode = comAdvanced;
    def->cli = ConfigOptionDef::nocli;
    def->set_default_value(new ConfigOptionString());

    def = this->add("printhost_apikey", coString);
    def->label = L("API Key / Password");
    def->tooltip = L("Snapmaker Orca can upload G-code files to a printer host. This field should contain "
        "the API Key or the password required for authentication.");
    def->mode = comAdvanced;
    def->cli = ConfigOptionDef::nocli;
    def->set_default_value(new ConfigOptionString());

    def = this->add("printhost_port", coString);
    def->label = L("Printer");
    def->tooltip = L("Name of the printer.");
    def->gui_type = ConfigOptionDef::GUIType::select_open;
    def->mode = comAdvanced;
    def->cli = ConfigOptionDef::nocli;
    def->set_default_value(new ConfigOptionString());

    def = this->add("printhost_cafile", coString);
    def->label = L("HTTPS CA File");
    def->tooltip = L("Custom CA certificate file can be specified for HTTPS OctoPrint connections, in crt/pem format. "
        "If left blank, the default OS CA certificate repository is used.");
    def->mode = comAdvanced;
    def->cli = ConfigOptionDef::nocli;
    def->set_default_value(new ConfigOptionString());

    // Options used by physical printers

    def = this->add("printhost_user", coString);
    def->label = L("User");
    //def->tooltip = L("");
    def->mode = comAdvanced;
    def->cli = ConfigOptionDef::nocli;
    def->set_default_value(new ConfigOptionString());

    def = this->add("printhost_password", coString);
    def->label = L("Password");
    //def->tooltip = L("");
    def->mode = comAdvanced;
    def->cli = ConfigOptionDef::nocli;
    def->set_default_value(new ConfigOptionString());

    // Only available on Windows.
    def = this->add("printhost_ssl_ignore_revoke", coBool);
    def->label = L("Ignore HTTPS certificate revocation checks");
    def->tooltip = L("Ignore HTTPS certificate revocation checks in case of missing or offline distribution points. "
        "One may want to enable this option for self signed certificates if connection fails.");
    def->mode = comAdvanced;
    def->cli = ConfigOptionDef::nocli;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("preset_names", coStrings);
    def->label = L("Printer preset names");
    def->tooltip = L("Names of presets related to the physical printer.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionStrings());

    def = this->add("printhost_authorization_type", coEnum);
    def->label = L("Authorization Type");
    //def->tooltip = L("");
    def->enum_keys_map = &ConfigOptionEnum<AuthorizationType>::get_enum_values();
    def->enum_values.push_back("key");
    def->enum_values.push_back("user");
    def->enum_labels.push_back(L("API key"));
    def->enum_labels.push_back(L("HTTP digest"));
    def->mode = comAdvanced;
    def->cli = ConfigOptionDef::nocli;
    def->set_default_value(new ConfigOptionEnum<AuthorizationType>(atKeyPassword));
    
    // temporary workaround for compatibility with older Slicer
    {
        def = this->add("preset_name", coString);
        def->set_default_value(new ConfigOptionString());
    }
}

void PrintConfigDef::init_fff_params()
{
    ConfigOptionDef* def;

    // Maximum extruder temperature, bumped to 1500 to support printing of glass.
    const int max_temp = 1500;

    def = this->add("reduce_crossing_wall", coBool);
    def->label = L("Avoid crossing walls");
    def->category = L("Quality");
    def->tooltip = L("Detour and avoid to travel across wall which may cause blob on surface");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("max_travel_detour_distance", coFloatOrPercent);
    def->label = L("Avoid crossing walls - Max detour length");
    def->category = L("Quality");
    def->tooltip = L("Maximum detour distance for avoiding crossing wall. "
                     "Don't detour if the detour distance is larger than this value. "
                     "Detour length could be specified either as an absolute value or as percentage (for example 50%) of a direct travel path. Zero to disable.");
    def->sidetext = L("mm or %");
    def->min = 0;
    def->max_literal = 1000;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloatOrPercent(0., false));

    // BBS
    def = this->add("supertack_plate_temp", coInts);
    def->label = L("Other layers");
    def->tooltip = L("Bed temperature for layers except the initial one. "
                     "A value of 0 means the filament does not support printing on this plate.");
    def->sidetext = u8"\u2103" /* °C */;	// degrees Celsius, don't need translation
    def->full_label = L("Bed temperature");
    def->min = 0;
    def->max = 120;
    def->set_default_value(new ConfigOptionInts{35});

    def = this->add("cool_plate_temp", coInts);
    def->label = L("Other layers");
    def->tooltip = L("Bed temperature for layers except the initial one. "
                     "A value of 0 means the filament does not support printing on this plate.");
    def->sidetext = u8"\u2103" /* °C */;	// degrees Celsius, don't need translation
    def->full_label = L("Bed temperature");
    def->min = 0;
    def->max = 300;
    def->set_default_value(new ConfigOptionInts{ 35 });

    def = this->add("textured_cool_plate_temp", coInts);
    def->label = L("Other layers");
    def->tooltip = L("Bed temperature for layers except the initial one. "
                     "A value of 0 means the filament does not support printing on this plate.");
    def->sidetext = u8"\u2103" /* °C */;	// degrees Celsius, don't need translation
    def->full_label = L("Bed temperature");
    def->min = 0;
    def->max = 300;
    def->set_default_value(new ConfigOptionInts{ 40 });

    def = this->add("eng_plate_temp", coInts);
    def->label = L("Other layers");
    def->tooltip = L("Bed temperature for layers except the initial one. "
                     "A value of 0 means the filament does not support printing on this plate.");
    def->sidetext = u8"\u2103" /* °C */;	// degrees Celsius, don't need translation
    def->full_label = L("Bed temperature");
    def->min = 0;
    def->max = 300;
    def->set_default_value(new ConfigOptionInts{ 45 });

    def = this->add("hot_plate_temp", coInts);
    def->label = L("Other layers");
    def->tooltip = L("Bed temperature for layers except the initial one. "
                     "A value of 0 means the filament does not support printing on this plate.");
    def->sidetext = u8"\u2103" /* °C */;	// degrees Celsius, don't need translation
    def->full_label = L("Bed temperature");
    def->min = 0;
    def->max = 300;
    def->set_default_value(new ConfigOptionInts{ 45 });

    def = this->add("textured_plate_temp", coInts);
    def->label = L("Other layers");
    def->tooltip = L("Bed temperature for layers except the initial one. "
                     "A value of 0 means the filament does not support printing on this plate.");
    def->sidetext = u8"\u2103" /* °C */;	// degrees Celsius, don't need translation
    def->full_label = L("Bed temperature");
    def->min = 0;
    def->max = 300;
    def->set_default_value(new ConfigOptionInts{45});

    def             = this->add("graphic_effect_plate_temp", coInts);
    def->label      = L("Other layers");
    def->tooltip    = L("Bed temperature for layers except the initial one. "
                           "A value of 0 means the filament does not support printing on this plate.");
    def->sidetext   = u8"\u2103" /* °C */; // degrees Celsius, don't need translation
    def->full_label = L("Bed temperature");
    def->min        = 0;
    def->max        = 300;
    def->set_default_value(new ConfigOptionInts{0});

    def = this->add("supertack_plate_temp_initial_layer", coInts);
    def->label = L("Initial layer");
    def->full_label = L("Initial layer bed temperature");
    def->tooltip = L("Bed temperature of the initial layer. "
                     "A value of 0 means the filament does not support printing on this plate.");
    def->sidetext = u8"\u2103" /* °C */;	// degrees Celsius, don't need translation
    def->min = 0;
    def->max = 120;
    def->set_default_value(new ConfigOptionInts{ 35 });

    def = this->add("cool_plate_temp_initial_layer", coInts);
    def->label = L("Initial layer");
    def->full_label = L("Initial layer bed temperature");
    def->tooltip = L("Bed temperature of the initial layer. "
                     "A value of 0 means the filament does not support printing on this plate.");
    def->sidetext = u8"\u2103" /* °C */;	// degrees Celsius, don't need translation
    def->min = 0;
    def->max = 120;
    def->set_default_value(new ConfigOptionInts{ 35 });

    def = this->add("textured_cool_plate_temp_initial_layer", coInts);
    def->label = L("Initial layer");
    def->full_label = L("Initial layer bed temperature");
    def->tooltip = L("Bed temperature of the initial layer. "
                     "A value of 0 means the filament does not support printing on this plate.");
    def->sidetext = u8"\u2103" /* °C */;	// degrees Celsius, don't need translation
    def->min = 0;
    def->max = 120;
    def->set_default_value(new ConfigOptionInts{ 40 });

    def = this->add("eng_plate_temp_initial_layer", coInts);
    def->label = L("Initial layer");
    def->full_label = L("Initial layer bed temperature");
    def->tooltip = L("Bed temperature of the initial layer. "
                     "A value of 0 means the filament does not support printing on this plate.");
    def->sidetext = u8"\u2103" /* °C */;	// degrees Celsius, don't need translation
    def->min = 0;
    def->max = 300;
    def->set_default_value(new ConfigOptionInts{ 45 });

    def = this->add("hot_plate_temp_initial_layer", coInts);
    def->label = L("Initial layer");
    def->full_label = L("Initial layer bed temperature");
    def->tooltip = L("Bed temperature of the initial layer. "
                     "A value of 0 means the filament does not support printing on this plate.");
    def->sidetext = u8"\u2103" /* °C */;	// degrees Celsius, don't need translation
    def->max = 300;
    def->set_default_value(new ConfigOptionInts{ 45 });

    def = this->add("textured_plate_temp_initial_layer", coInts);
    def->label = L("Initial layer");
    def->full_label = L("Initial layer bed temperature");
    def->tooltip = L("Bed temperature of the initial layer. "
                     "A value of 0 means the filament does not support printing on this plate.");
    def->sidetext = u8"\u2103" /* °C */;	// degrees Celsius, don't need translation
    def->min = 0;
    def->max = 300;
    def->set_default_value(new ConfigOptionInts{45});

    def             = this->add("graphic_effect_plate_temp_initial_layer", coInts);
    def->label      = L("Initial layer");
    def->full_label = L("Initial layer bed temperature");
    def->tooltip    = L("Bed temperature of the initial layer. "
                           "A value of 0 means the filament does not support printing on this plate.");
    def->sidetext   = u8"\u2103" /* °C */; // degrees Celsius, don't need translation
    def->min        = 0;
    def->max        = 300;
    def->set_default_value(new ConfigOptionInts{0});

    def = this->add("curr_bed_type", coEnum);
    def->label = L("Bed type");
    def->tooltip = L("Bed types supported by the printer.");
    def->mode = comSimple;
    def->enum_keys_map = &s_keys_map_BedType;
    // Orca: make sure the order of the values is the same as the BedType enum 
    def->enum_values.emplace_back("Cool Plate");
    def->enum_values.emplace_back("Engineering Plate");
    def->enum_values.emplace_back("High Temp Plate");
    def->enum_values.emplace_back("Textured PEI Plate");
    def->enum_values.emplace_back("Textured Cool Plate");
    def->enum_values.emplace_back("Supertack Plate");
    def->enum_labels.emplace_back(L("Smooth Cool Plate"));
    def->enum_labels.emplace_back(L("Engineering Plate"));
    def->enum_labels.emplace_back(L("Smooth High Temp Plate"));
    def->enum_labels.emplace_back(L("Textured PEI Plate"));
    def->enum_labels.emplace_back(L("Textured Cool Plate"));
    def->enum_labels.emplace_back(L("Cool Plate (SuperTack)"));
    // U1 only 3
    def->enum_values_u1.emplace_back("Textured PEI Plate");
    def->enum_values_u1.emplace_back("High Temp Plate");
    def->enum_values_u1.emplace_back("Graphic Effect Plate");
    def->enum_labels_u1.emplace_back(L("Textured PEI Plate"));
    def->enum_labels_u1.emplace_back(L("Smooth PEI Plate"));
    def->enum_labels_u1.emplace_back(L("Graphic Effect Plate"));
    // U1 use 7 when open support_multi_bed_types
    def->enum_values_ex.emplace_back("Cool Plate");
    def->enum_values_ex.emplace_back("Engineering Plate");
    def->enum_values_ex.emplace_back("High Temp Plate");
    def->enum_values_ex.emplace_back("Textured PEI Plate");
    def->enum_values_ex.emplace_back("Textured Cool Plate");
    def->enum_values_ex.emplace_back("Supertack Plate");
    def->enum_values_ex.emplace_back("Graphic Effect Plate");
    def->enum_labels_ex.emplace_back(L("Smooth Cool Plate"));
    def->enum_labels_ex.emplace_back(L("Engineering Plate"));
    def->enum_labels_ex.emplace_back(L("Smooth PEI Plate"));
    def->enum_labels_ex.emplace_back(L("Textured PEI Plate"));
    def->enum_labels_ex.emplace_back(L("Textured Cool Plate"));
    def->enum_labels_ex.emplace_back(L("Cool Steel Plate"));
    def->enum_labels_ex.emplace_back(L("Graphic Effect Plate"));
    def->set_default_value(new ConfigOptionEnum<BedType>(btPC));

    // Orca: allow profile maker to set default bed type in machine profile
    // This option won't be shown in the UI
    def = this->add("default_bed_type", coString);
    def->label = L("Default bed type");
    def->tooltip = L("Default bed type for the printer (supports both numeric and string format).");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionString());

    // BBS
    def             = this->add("first_layer_print_sequence", coInts);
    def->label      = L("First layer print sequence");
    def->min        = 0;
    def->max        = 16;
    def->set_default_value(new ConfigOptionInts{0});

    def        = this->add("other_layers_print_sequence", coInts);
    def->label = L("Other layers print sequence");
    def->min   = 0;
    def->max   = 16;
    def->set_default_value(new ConfigOptionInts{0});

    def        = this->add("other_layers_print_sequence_nums", coInt);
    def->label = L("The number of other layers print sequence");
    def->set_default_value(new ConfigOptionInt{0});

    def = this->add("first_layer_sequence_choice", coEnum);
    def->category = L("Quality");
    def->label = L("First layer filament sequence");
    def->enum_keys_map = &ConfigOptionEnum<LayerSeq>::get_enum_values();
    def->enum_values.push_back("Auto");
    def->enum_values.push_back("Customize");
    def->enum_labels.push_back(L("Auto"));
    def->enum_labels.push_back(L("Customize"));
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionEnum<LayerSeq>(flsAuto));

    def = this->add("other_layers_sequence_choice", coEnum);
    def->category = L("Quality");
    def->label = L("Other layers filament sequence");
    def->enum_keys_map = &ConfigOptionEnum<LayerSeq>::get_enum_values();
    def->enum_values.push_back("Auto");
    def->enum_values.push_back("Customize");
    def->enum_labels.push_back(L("Auto"));
    def->enum_labels.push_back(L("Customize"));
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionEnum<LayerSeq>(flsAuto));

    def = this->add("before_layer_change_gcode", coString);
    def->label = L("Before layer change G-code");
    def->tooltip = L("This G-code is inserted at every layer change before the Z lift.");
    def->multiline = true;
    def->full_width = true;
    def->height = 5;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionString());

    // Upstream Snapmaker 2.4.2 — paint penetration (from Bambu Studio c782fbb8).
    def = this->add("bottom_color_penetration_layers", coInt);
    def->label = L("Bottom paint penetration layers");
    def->category = L("Strength");
    def->sidetext = L("layers");
    def->tooltip = L("This is the number of layers of bottom paint penetration.");
    def->min = 0;
    def->set_default_value(new ConfigOptionInt(3));

    def = this->add("bottom_shell_layers", coInt);
    def->label = L("Bottom shell layers");
    def->category = L("Strength");
    def->sidetext = L("layers"); // ORCA add side text
    def->tooltip =  L("This is the number of solid layers of bottom shell, including the bottom "
                      "surface layer. When the thickness calculated by this value is thinner "
                      "than bottom shell thickness, the bottom shell layers will be increased.");
    def->full_label = L("Bottom shell layers");
    def->min = 0;
    def->set_default_value(new ConfigOptionInt(3));

    def = this->add("bottom_shell_thickness", coFloat);
    def->label = L("Bottom shell thickness");
    def->category = L("Strength");
    def->tooltip = L("The number of bottom solid layers is increased when slicing if the thickness calculated by bottom shell layers is "
                     "thinner than this value. This can avoid having too thin shell when layer height is small. 0 means that "
                     "this setting is disabled and thickness of bottom shell is absolutely determined by bottom shell layers.");
    def->full_label = L("Bottom shell thickness");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min = 0;
    def->set_default_value(new ConfigOptionFloat(0.));

    def = this->add("gap_fill_target", coEnum);
    def->label = L("Apply gap fill");
    def->category = L("Strength");
    def->tooltip = L("Enables gap fill for the selected solid surfaces. The minimum gap length that will be filled can be controlled "
                     "from the filter out tiny gaps option below.\n\n"
                     "Options:\n"
                     "1. Everywhere: Applies gap fill to top, bottom and internal solid surfaces for maximum strength\n"
                     "2. Top and Bottom surfaces: Applies gap fill to top and bottom surfaces only, balancing print speed, "
                     "reducing potential over extrusion in the solid infill and making sure the top and bottom surfaces have "
                     "no pinhole gaps\n"
                     "3. Nowhere: Disables gap fill for all solid infill areas\n\n"
                     "Note that if using the classic perimeter generator, gap fill may also be generated between perimeters, "
                     "if a full width line cannot fit between them. That perimeter gap fill is not controlled by this setting.\n\n"
                     "If you would like all gap fill, including the classic perimeter generated one, removed, "
                     "set the filter out tiny gaps value to a large number, like 999999.\n\n"
                     "However this is not advised, as gap fill between perimeters is contributing to the model's strength. "
                     "For models where excessive gap fill is generated between perimeters, a better option would be to "
                     "switch to the arachne wall generator and use this option to control whether the cosmetic top and "
                     "bottom surface gap fill is generated.");
    def->enum_keys_map = &ConfigOptionEnum<GapFillTarget>::get_enum_values();
    def->enum_values.push_back("everywhere");
    def->enum_values.push_back("topbottom");
    def->enum_values.push_back("nowhere");
    def->enum_labels.push_back(L("Everywhere"));
    def->enum_labels.push_back(L("Top and bottom surfaces"));
    def->enum_labels.push_back(L("Nowhere"));
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionEnum<GapFillTarget>(gftNowhere));

    def = this->add("enable_overhang_bridge_fan", coBools);
    def->label = L("Force cooling for overhangs and bridges");
    def->tooltip = L("Enable this option to allow adjustment of the part cooling fan speed for specifically for overhangs, internal and external "
                     "bridges. Setting the fan speed specifically for these features can improve overall print quality and reduce warping.");
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionBools{ true });

    def = this->add("overhang_fan_speed", coInts);
    def->label = L("Overhangs and external bridges fan speed");
    def->tooltip = L("Use this part cooling fan speed when printing bridges or overhang walls with an overhang threshold that exceeds "
                     "the value set in the 'Overhangs cooling threshold' parameter above. Increasing the cooling specifically for overhangs "
                     "and bridges can improve the overall print quality of these features.\n\n"
                     "Please note, this fan speed is clamped on the lower end by the minimum fan speed threshold set above. It is also adjusted "
                     "upwards up to the maximum fan speed threshold when the minimum layer time threshold is not met.");
    def->sidetext = "%";
    def->min = 0;
    def->max = 100;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInts { 100 });

    def = this->add("overhang_fan_threshold", coEnums);
    def->label = L("Overhang cooling activation threshold");
    // xgettext:no-c-format, no-boost-format
    def->tooltip = L("When the overhang exceeds this specified threshold, force the cooling fan to run at the 'Overhang Fan Speed' set below. "
                     "This threshold is expressed as a percentage, indicating the portion of each line's width that is unsupported by the layer "
                     "beneath it. Setting this value to 0% forces the cooling fan to run for all outer walls, regardless of the overhang degree.");
    //def->sidetext = "";
    def->enum_keys_map = &ConfigOptionEnum<OverhangFanThreshold>::get_enum_values();
    def->mode = comAdvanced;
    def->enum_values.emplace_back("0%");
    def->enum_values.emplace_back("10%");
    def->enum_values.emplace_back("25%");
    def->enum_values.emplace_back("50%");
    def->enum_values.emplace_back("75%");
    def->enum_values.emplace_back("95%");
    def->enum_labels.emplace_back("0%");
    def->enum_labels.emplace_back("10%");
    def->enum_labels.emplace_back("25%");
    def->enum_labels.emplace_back("50%");
    def->enum_labels.emplace_back("75%");
    def->enum_labels.emplace_back("95%");
    def->set_default_value(new ConfigOptionEnumsGeneric{ (int)Overhang_threshold_bridge });

    def = this->add("bridge_angle", coFloat);
    def->label = L("External bridge infill direction");
    def->category = L("Strength");
    // xgettext:no-c-format, no-boost-format
    def->tooltip = L("Bridging angle override. If left to zero, the bridging angle will be calculated "
        "automatically. Otherwise the provided angle will be used for external bridges. "
        "Use 180°for zero angle.");
    def->sidetext = "°";	// degrees, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.));
    
    // ORCA: Internal bridge angle override
    def = this->add("internal_bridge_angle", coFloat);
    def->label = L("Internal bridge infill direction");
    def->category = L("Strength");
    def->tooltip = L("Internal bridging angle override. If left to zero, the bridging angle will be calculated "
        "automatically. Otherwise the provided angle will be used for internal bridges. "
        "Use 180°for zero angle.\n\nIt is recommended to leave it at 0 unless there is a specific model need not to.");
    def->sidetext = "°";	// degrees, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.));

    // NEOTKO_BRIDGE_TAG — s230: "Bridging infill extra expansion" (concepto tomado de
    // Simplify3D). Orca YA expande las superficies de bridge hacia el sólido vecino para
    // anclarlas (LayerRegion::process_external_surfaces, expansion_bottom_bridge =
    // shell_width*sqrt(2)), pero esa cantidad está CABLEADA y atada al número de paredes:
    // subir wall_loops por rigidez cambia de rebote el agarre de todos los puentes, que es
    // un acoplamiento que nadie pide. Esta clave añade milímetros ENCIMA de lo que ya hace.
    // Aditiva pura: 0 = comportamiento actual byte-idéntico.
    def = this->add("bridge_expansion_extra", coFloat);
    def->label = L("Bridging infill extra expansion");
    def->category = L("Quality");
    def->tooltip = L("Extra distance the bridging infill grows into the surrounding area of the "
                     "same part, on top of the automatic expansion.\n\n"
                     "The bridge then starts extruding over solid material before it reaches the "
                     "gap, so the strand is already anchored when it begins to span. Raise this if "
                     "bridges detach or curl at their ends.\n\n"
                     "With a large value the bridge takes over the whole surrounding region and the "
                     "entire layer prints as one continuous bridge — useful to remove the seam "
                     "artefact where the bridged area meets the supported area. There is no cap: "
                     "set it as high as you need.\n\n"
                     "0 = automatic expansion only (unchanged behaviour). The automatic amount is "
                     "derived from the wall count, so this setting also lets you decouple bridge "
                     "anchoring from the number of walls.");
    def->sidetext = L("mm");
    def->min = 0;
    def->max = 999;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0));

    def = this->add("bridge_density", coPercent);
    def->label = L("External bridge density");
    def->category = L("Strength");
    def->tooltip = L("Controls the density (spacing) of external bridge lines. 100% means solid bridge. Default is 100%.\n\n"
                     "Lower density external bridges can help improve reliability as there is more space for air to circulate "
                     "around the extruded bridge, improving its cooling speed.");
    def->sidetext = "%";
    def->min = 10;
    def->max = 100;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionPercent(100));

    def = this->add("internal_bridge_density", coPercent);
    def->label = L("Internal bridge density");
    def->category = L("Strength");
    def->tooltip = L("Controls the density (spacing) of internal bridge lines. 100% means solid bridge. Default is 100%.\n\n"
                     "Lower density internal bridges can help reduce top surface pillowing and improve internal bridge reliability as there is more space for "
                     "air to circulate around the extruded bridge, improving its cooling speed.\n\n"
                     "This option works particularly well when combined with the second internal bridge over infill option, "
                     "further improving internal bridging structure before solid infill is extruded.");
    def->sidetext = "%";
    def->min = 10;
    def->max = 100;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionPercent(100));

    def = this->add("bridge_flow", coFloat);
    def->label = L("Bridge flow ratio");
    def->category = L("Quality");
    def->tooltip = L("Decrease this value slightly (for example 0.9) to reduce the amount of material for bridge, to improve sag.\n\n"
                     "The actual bridge flow used is calculated by multiplying this value with the filament flow ratio, and if set, the object's flow ratio.");
    def->min = 0;
    def->max = 2.0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(1));

    def = this->add("internal_bridge_flow", coFloat);
    def->label = L("Internal bridge flow ratio");
    def->category = L("Quality");
    def->tooltip = L("This value governs the thickness of the internal bridge layer. This is the first layer over sparse infill. Decrease this value slightly (for example 0.9) to improve surface quality over sparse infill."
                     "\n\nThe actual internal bridge flow used is calculated by multiplying this value with the bridge flow ratio, the filament flow ratio, and if set, the object's flow ratio.");
    def->min = 0;
    def->max = 2.0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(1));

    def = this->add("top_solid_infill_flow_ratio", coFloat);
    def->label = L("Top surface flow ratio");
    def->category = L("Advanced");
    def->tooltip = L("This factor affects the amount of material for top solid infill. "
                     "You can decrease it slightly to have smooth surface finish.\n\n"
                     "The actual top surface flow used is calculated by multiplying this value with the filament flow ratio, and if set, the object's flow ratio.");
    def->min = 0;
    def->max = 2;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(1));

    def = this->add("bottom_solid_infill_flow_ratio", coFloat);
    def->label = L("Bottom surface flow ratio");
    def->category = L("Advanced");
    def->tooltip = L("This factor affects the amount of material for bottom solid infill.\n\n"
                     "The actual bottom solid infill flow used is calculated by multiplying this value with the filament flow ratio, and if set, the object's flow ratio.");
    def->min = 0;
    def->max = 2;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(1));


    def = this->add("precise_outer_wall",coBool);
    def->label = L("Precise wall");
    def->category = L("Quality");
    def->tooltip  = L("Improve shell precision by adjusting outer wall spacing. This also improves layer consistency. NOTE: This option "
                       "will be ignored for outer-inner or inner-outer-inner wall sequences.");
    def->set_default_value(new ConfigOptionBool{true});

    def = this->add("only_one_wall_top", coBool);
    def->label = L("Only one wall on top surfaces");
    def->category = L("Quality");
    def->tooltip = L("Use only one wall on flat top surfaces, to give more space to the top infill pattern.");
    def->set_default_value(new ConfigOptionBool(false));

    // the tooltip is copied from SuperStudio
    def = this->add("min_width_top_surface", coFloatOrPercent);
    def->label = L("One wall threshold");
    def->category = L("Quality");
    // xgettext:no-c-format, no-boost-format
    def->tooltip = L("If a top surface has to be printed and it's partially covered by another layer, it won't be considered at a top layer where its width is below this value."
        " This can be useful to not let the 'one perimeter on top' trigger on surface that should be covered only by perimeters."
        " This value can be a mm or a % of the perimeter extrusion width."
        "\nWarning: If enabled, artifacts can be created if you have some thin features on the next layer, like letters. Set this setting to 0 to remove these artifacts.");
    def->sidetext = L("mm or %");
    def->ratio_over = "inner_wall_line_width";
    def->min = 0;
    def->max_literal = 15;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloatOrPercent(300, true));

    def = this->add("only_one_wall_first_layer", coBool);
    def->label = L("Only one wall on first layer");
    def->category = L("Quality");
    def->tooltip = L("Use only one wall on first layer, to give more space to the bottom infill pattern.");
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("extra_perimeters_on_overhangs", coBool);
    def->label = L("Extra perimeters on overhangs");
    def->category = L("Quality");
    def->tooltip = L("Create additional perimeter paths over steep overhangs and areas where bridges cannot be anchored.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("overhang_reverse", coBool);
    def->label = L("Reverse on even");
    def->full_label = L("Overhang reversal");
    def->category = L("Quality");
    def->tooltip = L("Extrude perimeters that have a part over an overhang in the reverse direction on even layers. This alternating pattern can drastically improve steep overhangs.\n\nThis setting can also help reduce part warping due to the reduction of stresses in the part walls.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("overhang_reverse_internal_only", coBool);
    def->label = L("Reverse only internal perimeters");
    def->full_label = L("Reverse only internal perimeters");
    def->category = L("Quality");
    def->tooltip = L("Apply the reverse perimeters logic only on internal perimeters.\n\n"
                     "This setting greatly reduces part stresses as they are now distributed in alternating directions. "
                     "This should reduce part warping while also maintaining external wall quality. "
                     "This feature can be very useful for warp prone material, like ABS/ASA, and also for elastic filaments, like TPU and Silk PLA. "
                     "It can also help reduce warping on floating regions over supports.\n\nFor this setting to be the most effective, "
                     "it is recommended to set the Reverse Threshold to 0 so that all internal walls print in alternating directions on even layers irrespective of their overhang degree.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("counterbore_hole_bridging", coEnum);
    def->label = L("Bridge counterbore holes");
    def->category = L("Quality");
    def->tooltip  = L(
        "This option creates bridges for counterbore holes, allowing them to be printed without support. Available modes include:\n"
         "1. None: No bridge is created\n"
         "2. Partially Bridged: Only a part of the unsupported area will be bridged\n"
         "3. Sacrificial Layer: A full sacrificial bridge layer is created");
    def->mode = comAdvanced;
    def->enum_keys_map = &ConfigOptionEnum<CounterboreHoleBridgingOption>::get_enum_values();
    def->enum_values.emplace_back("none");
    def->enum_values.emplace_back("partiallybridge");
    def->enum_values.emplace_back("sacrificiallayer");
    def->enum_labels.emplace_back(L("None"));
    def->enum_labels.emplace_back(L("Partially bridged"));
    def->enum_labels.emplace_back(L("Sacrificial layer"));
    def->set_default_value(new ConfigOptionEnum<CounterboreHoleBridgingOption>(chbNone));

    def = this->add("overhang_reverse_threshold", coFloatOrPercent);
    def->label = L("Reverse threshold");
    def->full_label = L("Overhang reversal threshold");
    def->category = L("Quality");
    // xgettext:no-c-format, no-boost-format
    def->tooltip = L("Number of mm the overhang need to be for the reversal to be considered useful. Can be a % of the perimeter width."
                     "\nValue 0 enables reversal on every even layers regardless."
                     "\nWhen Detect overhang wall is not enabled, this option is ignored and reversal happens on every even layers regardless.");
    def->sidetext = L("mm or %");
    def->ratio_over = "line_width";
    def->min = 0;
    def->max_literal = 20;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloatOrPercent(50, true));

    def = this->add("enable_overhang_speed", coBools);
    def->label = L("Slow down for overhang");
    def->category = L("Speed");
    def->tooltip = L("Enable this option to slow printing down for different overhang degree.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBools{ true });
    
    // NEOTKO_OVERHANGSHADOW_TAG / NeotkoLIBRE — LIBREMODE.md §3, Tier B (hidden unless LibreMode is on).
    def = this->add("overhang_shadow_inner_wall", coBool);
    def->label = L("Slow down inner walls next to overhangs");
    def->category = L("Speed");
    def->tooltip = L("Give the inner wall a share of the slowdown its overhanging neighbour gets.\n\n"
                     "The outer wall of an overhang is printed onto the inner wall next to it, and that "
                     "inner wall went down at full speed a few seconds earlier because it is itself "
                     "supported. This makes the anchor as careful as the wall it has to hold up.\n\n"
                     "Costs nothing away from an overhang: a wall with solid material under it is graded "
                     "the same either way. Requires \'Slow down for overhang\', and has no effect when "
                     "walls are printed outer wall first.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool{ false });

    def = this->add("overhang_shadow_speed_ratio", coPercent);
    def->label = L("Inner wall slowdown");
    def->category = L("Speed");
    def->tooltip = L("How much of the neighbouring wall's treatment this wall borrows. 100% grades the "
                     "inner wall exactly as if it were the overhanging wall itself, which also brings the "
                     "overhang fan with it. 50% takes it halfway. 0% disables the effect.\n\n"
                     "The default of 30% is deliberately gentle: enough to make the anchor more likely to "
                     "be there, without a speed change large enough to show on the wall.");
    def->sidetext = L("%");
    def->min = 0;
    def->max = 100;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionPercent(30));

    def = this->add("overhang_shadow_distance", coPercent);
    def->label = L("Inner wall reach");
    def->category = L("Speed");
    def->tooltip = L("How far outwards to look for the wall being mirrored, as a percentage of line "
                     "width. 100% is the wall immediately next to this one. Larger values mirror "
                     "something further out, so the slowdown reaches deeper into the walls.\n\n"
                     "The default of 200% looks two line widths out, which catches the overhang even "
                     "where it starts a little beyond the neighbouring wall.");
    def->sidetext = L("%");
    def->min = 0;
    def->max = 1000;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionPercent(200));

    def = this->add("slowdown_for_curled_perimeters", coBools);
    def->label = L("Slow down for curled perimeters");
    def->category = L("Speed");
    // xgettext:no-c-format, no-boost-format
    def->tooltip = L("Enable this option to slow down printing in areas where perimeters may have curled upwards. "
                     "For example, additional slowdown will be applied when printing overhangs on sharp corners like the "
                     "front of the Benchy hull, reducing curling which compounds over multiple layers.\n\n"
                     "It is generally recommended to have this option switched on unless your printer cooling is powerful enough or the "
                     "print speed slow enough that perimeter curling does not happen. If printing with a high external perimeter speed, "
                     "this parameter may introduce slight artifacts when slowing down due to the large variance in print speeds. "
                     "If you notice artifacts, ensure your pressure advance is tuned correctly.\n\n"
                     "Note: When this option is enabled, overhang perimeters are treated like overhangs, meaning the overhang speed is "
                     "applied even if the overhanging perimeter is part of a bridge. For example, when the perimeters are 100% overhanging"
                     ", with no wall supporting them from underneath, the 100% overhang speed will be applied.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBools{ true });

    def = this->add("overhang_1_4_speed", coFloatsOrPercents);
    def->label = "(10%, 25%)";
    def->category = L("Speed");
    def->full_label = "(10%, 25%)";
    //def->tooltip = L("Speed for line of wall which has degree of overhang between 10% and 25% line width. "
    //                 "0 means using original wall speed.");
    def->sidetext = L("mm/s or %");
    def->ratio_over = "outer_wall_speed";
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloatsOrPercents { FloatOrPercent{0., false} });

    def = this->add("overhang_2_4_speed", coFloatsOrPercents);
    def->label = "[25%, 50%)";
    def->category = L("Speed");
    def->full_label = "[25%, 50%)";
    //def->tooltip = L("Speed for line of wall which has degree of overhang between 25% and 50% line width. "
    //                 "0 means using original wall speed.");
    def->sidetext = L("mm/s or %");
    def->ratio_over = "outer_wall_speed";
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloatsOrPercents { FloatOrPercent{0., false} });

    def = this->add("overhang_3_4_speed", coFloatsOrPercents);
    def->label = "[50%, 75%)";
    def->category = L("Speed");
    def->full_label = "[50%, 75%)";
    //def->tooltip = L("Speed for line of wall which has degree of overhang between 50% and 75% line width. "
    //                 "0 means using original wall speed.");
    def->sidetext = L("mm/s or %");
    def->ratio_over = "outer_wall_speed";
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloatsOrPercents { FloatOrPercent{0., false} });

    def = this->add("overhang_4_4_speed", coFloatsOrPercents);
    def->label = "[75%, 100%)";
    def->category = L("Speed");
    def->full_label = "[75%, 100%)";
    //def->tooltip = L("Speed for line of wall which has degree of overhang between 75% and 100% line width. "
    //                 "0 means using original wall speed.");
    def->sidetext = L("mm/s or %");
    def->ratio_over = "outer_wall_speed";
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloatsOrPercents { FloatOrPercent{0., false} });

    def = this->add("bridge_speed", coFloats);
    def->label = L("External");
    def->category = L("Speed");
    def->tooltip = L("Speed of the externally visible bridge extrusions.\n\n"
                     "In addition, if Slow down for curled perimeters is disabled or Classic overhang mode is enabled, "
                     "it will be the print speed of overhang walls that are supported by less than 13%, "
                     "whether they are part of a bridge or an overhang.");
    def->sidetext = "mm/s";	// milimeters per second, don't need translation
    def->min = 1;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 25. });

    def = this->add("internal_bridge_speed", coFloatsOrPercents);
    def->label = L("Internal");
    def->category = L("Speed");
    def->tooltip = L("Speed of internal bridges. If the value is expressed as a percentage, it will be calculated based on the bridge_speed. Default value is 150%.");
    def->sidetext = L("mm/s or %");
    def->ratio_over = "bridge_speed";
    def->min = 1;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloatsOrPercents { FloatOrPercent{150., true} });

    def = this->add("brim_width", coFloat);
    def->label = L("Brim width");
    def->category = L("Support");
    def->tooltip = L("Distance from model to the outermost brim line.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min = 0;
    def->max = 100;
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionFloat(0.));

    def = this->add("brim_type", coEnum);
    def->label = L("Brim type");
    def->category = L("Support");
    def->tooltip = L("This controls the generation of the brim at outer and/or inner side of models. "
                     "Auto means the brim width is analyzed and calculated automatically.");
    def->enum_keys_map = &ConfigOptionEnum<BrimType>::get_enum_values();
    def->enum_values.emplace_back("auto_brim");
    def->enum_values.emplace_back("brim_ears");
    def->enum_values.emplace_back("painted");
    def->enum_values.emplace_back("outer_only");
    def->enum_values.emplace_back("inner_only");
    def->enum_values.emplace_back("outer_and_inner");
    def->enum_values.emplace_back("no_brim");
    def->enum_labels.emplace_back(L("Auto"));
    def->enum_labels.emplace_back(L("Mouse ear"));
    def->enum_labels.emplace_back(L("Painted"));
    def->enum_labels.emplace_back(L("Outer brim only"));
    def->enum_labels.emplace_back(L("Inner brim only"));
    def->enum_labels.emplace_back(L("Outer and inner brim"));
    def->enum_labels.emplace_back(L("No-brim"));
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionEnum<BrimType>(btAutoBrim));

    def = this->add("brim_object_gap", coFloat);
    def->label = L("Brim-object gap");
    def->category = L("Support");
    def->tooltip = L("A gap between innermost brim line and object can make brim be removed more easily.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min = 0;
    def->max = 2;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.));

    def = this->add("brim_ears", coBool);
    def->label = L("Brim ears");
    def->category = L("Support");
    def->tooltip = L("Only draw brim over the sharp edges of the model.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("brim_ears_max_angle", coFloat);
    def->label = L("Brim ear max angle");
    def->category = L("Support");
    def->tooltip = L("Maximum angle to let a brim ear appear.\n"
                     "If set to 0, no brim will be created.\n"
                     "If set to ~180, brim will be created on everything but straight sections.");
    def->sidetext = "°";	// degrees, don't need translation
    def->min = 0;
    def->max = 180;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(125));

    def = this->add("brim_ears_detection_length", coFloat);
    def->label = L("Brim ear detection radius");
    def->category = L("Support");
    def->tooltip = L("The geometry will be decimated before detecting sharp angles. "
                     "This parameter indicates the minimum length of the deviation for the decimation.\n"
                     "0 to deactivate.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(1));

    def = this->add("compatible_printers", coStrings);
    def->label = L("Select printers");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionStrings());
    def->cli = ConfigOptionDef::nocli;

    //BBS.
    def        = this->add("upward_compatible_machine", coStrings);
    def->label = L("upward compatible machine");
    def->mode  = comAdvanced;
    def->set_default_value(new ConfigOptionStrings());
    def->cli   = ConfigOptionDef::nocli;

    def = this->add("compatible_printers_condition", coString);
    def->label = L("Condition");
    def->tooltip = L("A boolean expression using the configuration values of an active printer profile. "
                  "If this expression evaluates to true, this profile is considered compatible "
                  "with the active printer profile.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionString());
    def->cli = ConfigOptionDef::nocli;

    def = this->add("compatible_prints", coStrings);
    def->label = L("Select profiles");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionStrings());
    def->cli = ConfigOptionDef::nocli;

    def = this->add("compatible_prints_condition", coString);
    def->label = L("Condition");
    def->tooltip = L("A boolean expression using the configuration values of an active print profile. "
                  "If this expression evaluates to true, this profile is considered compatible "
                  "with the active print profile.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionString());
    def->cli = ConfigOptionDef::nocli;

    // The following value is to be stored into the project file (AMF, 3MF, Config ...)
    // and it contains a sum of "compatible_printers_condition" values over the print and filament profiles.
    def = this->add("compatible_machine_expression_group", coStrings);
    def->set_default_value(new ConfigOptionStrings());
    def->cli = ConfigOptionDef::nocli;
    def = this->add("compatible_process_expression_group", coStrings);
    def->set_default_value(new ConfigOptionStrings());
    def->cli = ConfigOptionDef::nocli;

    //BBS: add logic for checking between different system presets
    def = this->add("different_settings_to_system", coStrings);
    def->set_default_value(new ConfigOptionStrings());
    def->cli = ConfigOptionDef::nocli;

    def = this->add("print_compatible_printers", coStrings);
    def->set_default_value(new ConfigOptionStrings());
    def->cli = ConfigOptionDef::nocli;

    def = this->add("print_sequence", coEnum);
    def->label = L("Print sequence");
    def->tooltip = L("Print sequence, layer by layer or object by object.");
    def->enum_keys_map = &ConfigOptionEnum<PrintSequence>::get_enum_values();
    def->enum_values.push_back("by layer");
    def->enum_values.push_back("by object");
    def->enum_labels.push_back(L("By layer"));
    def->enum_labels.push_back(L("By object"));
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionEnum<PrintSequence>(PrintSequence::ByLayer));

    def = this->add("print_order", coEnum);
    def->label = L("Intra-layer order");
    def->tooltip = L("Print order within a single layer.");
    def->enum_keys_map = &ConfigOptionEnum<PrintOrder>::get_enum_values();
    def->enum_values.push_back("default");
    def->enum_values.push_back("as_obj_list");
    def->enum_labels.push_back(L("Default"));
    def->enum_labels.push_back(L("As object list"));
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionEnum<PrintOrder>(PrintOrder::Default));

    def = this->add("slow_down_for_layer_cooling", coBools);
    def->label = L("Slow printing down for better layer cooling");
    def->tooltip = L("Enable this option to slow printing speed down to make the final layer time not shorter than "
                     "the layer time threshold in \"Max fan speed threshold\", so that layer can be cooled for longer time. "
                     "This can improve the cooling quality for needle and small details.");
    def->set_default_value(new ConfigOptionBools { true });

    def = this->add("default_acceleration", coFloats);
    def->label = L("Normal printing");
    def->tooltip = L("The default acceleration of both normal printing and travel except initial layer.");
    def->sidetext = u8"mm/s²";	// milimeters per second per second, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 500.0 });

    def = this->add("default_filament_profile", coStrings);
    def->label = L("Default filament profile");
    def->tooltip = L("Default filament profile when switching to this machine profile.");
    def->set_default_value(new ConfigOptionStrings());
    def->cli = ConfigOptionDef::nocli;

    def = this->add("default_print_profile", coString);
    def->label = L("Default process profile");
    def->tooltip = L("Default process profile when switching to this machine profile.");
    def->set_default_value(new ConfigOptionString());
    def->cli = ConfigOptionDef::nocli;

    def = this->add("activate_air_filtration",coBools);
    def->label = L("Activate air filtration");
    def->tooltip = L("Activate for better air filtration. G-code command: M106 P3 S(0-255)");
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionBools{false});

    def = this->add("during_print_exhaust_fan_speed", coInts);
    def->label   = L("Fan speed");
    def->tooltip=L("Speed of exhaust fan during printing. This speed will override the speed in filament custom G-code.");
    def->sidetext = "%";
    def->min=0;
    def->max=100;
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionInts{60});

    def = this->add("complete_print_exhaust_fan_speed", coInts);
    def->label = L("Fan speed");
    def->tooltip=L("Speed of exhaust fan after printing completes.");
    def->sidetext = "%";
    def->min=0;
    def->max=100;
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionInts{80});

    def = this->add("close_fan_the_first_x_layers", coInts);
    def->label = L("No cooling for the first");
    def->tooltip = L("Turn off all cooling fans for the first few layers. "
                     "This can be used to improve build plate adhesion.");
    def->sidetext = L("layers");
    def->min = 0;
    def->max = 1000;
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionInts { 1 });

    def = this->add("bridge_no_support", coBool);
    def->label = L("Don't support bridges");
    def->category = L("Support");
    def->tooltip = L("Don't support the whole bridge area which make support very large. "
                     "Bridges can usually be printed directly without support if not very long.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("thick_bridges", coBool);
    def->label = L("Thick external bridges");
    def->category = L("Quality");
    def->tooltip = L("If enabled, bridges are more reliable, can bridge longer distances, but may look worse. "
        "If disabled, bridges look better but are reliable just for shorter bridged distances.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("thick_internal_bridges", coBool);
    def->label = L("Thick internal bridges");
    def->category = L("Quality");
    // NEOTKO_BRIDGE_TAG — s230: la coletilla de LibreMode va aquí porque es el único tooltip
    // por-clave disponible (Field no expone setter por-instancia). Se confunde con facilidad
    // con "Thick external bridges", que está justo encima, se llama casi igual y NO se grisa.
    def->tooltip  = L("If enabled, thick internal bridges will be used. It's usually recommended to have this feature turned on. However, "
                       "consider turning it off if you are using large nozzles.\n\n"
                       "Greyed out in LibreMode: LibreMode removes internal bridges entirely, so every "
                       "internal-bridge setting has no effect there. This does NOT affect \"Thick external "
                       "bridges\" above, which stays editable in both modes.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(true));
    
    def = this->add("enable_extra_bridge_layer", coEnum);
    def->label = L("Extra bridge layers (beta)");
    def->category = L("Quality");
    def->tooltip = L("This option enables the generation of an extra bridge layer over internal and/or external bridges.\n\n"
                     "Extra bridge layers help improve bridge appearance and reliability, as the solid infill is better supported. "
                     "This is especially useful in fast printers, where the bridge and solid infill speeds vary greatly. "
                     "The extra bridge layer results in reduced pillowing on top surfaces, as well as reduced separation of the external bridge layer from its surrounding perimeters.\n\n"
                     "It is generally recommended to set this to at least 'External bridge only', unless specific issues with the sliced model are found.\n\n"
                     "Options:\n"
                     "1. Disabled - does not generate second bridge layers. This is the default and is set for compatibility purposes\n"
                     "2. External bridge only - generates second bridge layers for external-facing bridges only. Please note that small bridges that are shorter "
                     "or narrower than the set number of perimeters will be skipped as they would not benefit from a second bridge layer. If generated, "
                     "the second bridge layer will be extruded parallel to the first bridge layer to reinforce the bridge strength\n"
                     "3. Internal bridge only - generates second bridge layers for internal bridges over sparse infill only. "
                     "Please note that the internal bridges count towards the top shell layer count of your model. "
                     "The second internal bridge layer will be extruded as close to perpendicular to the first as possible. "
                     "If multiple regions in the same island, with varying bridge angles are present, the last region of that island will be selected as the angle reference\n"
                     "4. Apply to all - generates second bridge layers for both internal and external-facing bridges\n");

    def->enum_keys_map = &ConfigOptionEnum<EnableExtraBridgeLayer>::get_enum_values();
    def->enum_values.push_back("disabled");
    def->enum_values.push_back("external_bridge_only");
    def->enum_values.push_back("internal_bridge_only");
    def->enum_values.push_back("apply_to_all");
    def->enum_labels.push_back(L("Disabled"));
    def->enum_labels.push_back(L("External bridge only"));
    def->enum_labels.push_back(L("Internal bridge only"));
    def->enum_labels.push_back(L("Apply to all"));
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionEnum<EnableExtraBridgeLayer>(eblDisabled));

    def = this->add("dont_filter_internal_bridges", coEnum);
    def->label = L("Filter out small internal bridges");
    def->category = L("Quality");
    def->tooltip = L("This option can help reduce pillowing on top surfaces in heavily slanted or curved models.\n"
                     "By default, small internal bridges are filtered out and the internal solid infill is printed "
                     "directly over the sparse infill. This works well in most cases, speeding up printing without "
                     "too much compromise on top surface quality.\n"
                     "However, in heavily slanted or curved models, especially where too low a sparse infill density "
                     "is used, this may result in curling of the unsupported solid infill, causing pillowing.\n"
                     "Enabling limited filtering or no filtering will print internal bridge layer over slightly "
                     "unsupported internal solid infill. The options below control the sensitivity of the filtering, "
                     "i.e. they control where internal bridges are created:\n"
                     "1. Filter - enables this option. This is the default behavior and works well in most cases\n"
                     "2. Limited filtering - creates internal bridges on heavily slanted surfaces while avoiding "
                     "unnecessary bridges. This works well for most difficult models\n"
                     "3. No filtering - creates internal bridges on every potential internal overhang. This option is "
                     "useful for heavily slanted top surface models; however, in most cases, it creates too many "
                     "unnecessary bridges");
    def->enum_keys_map = &ConfigOptionEnum<InternalBridgeFilter>::get_enum_values();
    def->enum_values.push_back("disabled");
    def->enum_values.push_back("limited");
    def->enum_values.push_back("nofilter");
    def->enum_labels.push_back(L("Filter"));
    def->enum_labels.push_back(L("Limited filtering"));
    def->enum_labels.push_back(L("No filtering"));
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionEnum<InternalBridgeFilter>(ibfDisabled));


    def = this->add("max_bridge_length", coFloat);
    def->label = L("Max bridge length");
    def->category = L("Support");
    def->tooltip = L("Max length of bridges that don't need support. Set it to 0 if you want all bridges to be supported, and set it to a very large value if you don't want any bridges to be supported.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(10));

    def = this->add("machine_end_gcode", coString);
    def->label = L("End G-code");
    def->tooltip = L("End G-code when finishing the entire print.");
    def->multiline = true;
    def->full_width = true;
    def->height = 12;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionString("M104 S0 ; turn off temperature\nG28 X0  ; home X axis\nM84     ; disable motors\n"));

    def             = this->add("printing_by_object_gcode", coString);
    def->label      = L("Between Object G-code");
    def->tooltip    = L("Insert G-code between objects. This parameter will only come into effect when you print your models object by object.");
    def->multiline  = true;
    def->full_width = true;
    def->height     = 12;
    def->mode       = comAdvanced;
    def->set_default_value(new ConfigOptionString());

    def = this->add("filament_end_gcode", coStrings);
    def->label = L("End G-code");
    def->tooltip = L("End G-code when finishing the printing of this filament.");
    def->multiline = true;
    def->full_width = true;
    def->height = 120;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionStrings { " " });

    def = this->add("ensure_vertical_shell_thickness", coEnum);
    def->label = L("Ensure vertical shell thickness");
    def->category = L("Strength");
    def->tooltip  = L(
        "Add solid infill near sloping surfaces to guarantee the vertical shell thickness (top+bottom solid layers)\nNone: No solid infill "
         "will be added anywhere. Caution: Use this option carefully if your model has sloped surfaces\nCritical Only: Avoid adding solid infill for walls\nModerate: Add solid infill for heavily "
         "sloping surfaces only\nAll: Add solid infill for all suitable sloping surfaces\nDefault value is All.");
    def->enum_keys_map = &ConfigOptionEnum<EnsureVerticalShellThickness>::get_enum_values();
    def->enum_values.push_back("none");
    def->enum_values.push_back("ensure_critical_only");
    def->enum_values.push_back("ensure_moderate");
    def->enum_values.push_back("ensure_all");
    def->enum_labels.push_back(L("None"));
    def->enum_labels.push_back(L("Critical Only"));
    def->enum_labels.push_back(L("Moderate"));
    def->enum_labels.push_back(L("All"));
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionEnum<EnsureVerticalShellThickness>(EnsureVerticalShellThickness::evstAll));
    
    auto def_top_fill_pattern = def = this->add("top_surface_pattern", coEnum);
    def->label = L("Top surface pattern");
    def->category = L("Strength");
    def->tooltip = L("Line pattern of top surface infill.");
    def->enum_keys_map = &ConfigOptionEnum<InfillPattern>::get_enum_values();
    def->enum_values.push_back("monotonic");
    def->enum_values.push_back("monotonicline");
    def->enum_values.push_back("rectilinear");
    def->enum_values.push_back("alignedrectilinear");
    def->enum_values.push_back("concentric");
    def->enum_values.push_back("hilbertcurve");
    def->enum_values.push_back("archimedeanchords");
    def->enum_values.push_back("octagramspiral");
    def->enum_labels.push_back(L("Monotonic"));
    def->enum_labels.push_back(L("Monotonic line"));
    def->enum_labels.push_back(L("Rectilinear"));
    def->enum_labels.push_back(L("Aligned Rectilinear"));
    def->enum_labels.push_back(L("Concentric"));
    def->enum_labels.push_back(L("Hilbert Curve"));
    def->enum_labels.push_back(L("Archimedean Chords"));
    def->enum_labels.push_back(L("Octagram Spiral"));
    def->set_default_value(new ConfigOptionEnum<InfillPattern>(ipMonotonicLine));

    def = this->add("bottom_surface_pattern", coEnum);
    def->label = L("Bottom surface pattern");
    def->category = L("Strength");
    def->tooltip = L("Line pattern of bottom surface infill, not bridge infill.");
    def->enum_keys_map = &ConfigOptionEnum<InfillPattern>::get_enum_values();
    def->enum_values = def_top_fill_pattern->enum_values;
    def->enum_labels = def_top_fill_pattern->enum_labels;
    def->set_default_value(new ConfigOptionEnum<InfillPattern>(ipMonotonic));

	def                = this->add("internal_solid_infill_pattern", coEnum);
    def->label         = L("Internal solid infill pattern");
    def->category      = L("Strength");
    def->tooltip       = L("Line pattern of internal solid infill. if the detect narrow internal solid infill be enabled, the concentric pattern will be used for the small area.");
    def->enum_keys_map = &ConfigOptionEnum<InfillPattern>::get_enum_values();
    def->enum_values   = def_top_fill_pattern->enum_values;
    def->enum_labels   = def_top_fill_pattern->enum_labels;
    def->set_default_value(new ConfigOptionEnum<InfillPattern>(ipMonotonic));

    // NEOTKO_MULTIPASS_TAG_START — Penultimate solid infill pattern (Sandwich, Fase 2)
    def                = this->add("penultimate_solid_infill_pattern", coEnum);
    def->label         = L("Penultimate solid infill pattern");
    def->category      = L("Strength");
    def->tooltip       = L("Line pattern of the penultimate solid infill (the solid layers just "
                           "below the top surface). Keep Monotonic Line when using PathBlend or "
                           "ColorStitch on the penultimate role.");
    def->enum_keys_map = &ConfigOptionEnum<InfillPattern>::get_enum_values();
    def->enum_values   = def_top_fill_pattern->enum_values;
    def->enum_labels   = def_top_fill_pattern->enum_labels;
    def->set_default_value(new ConfigOptionEnum<InfillPattern>(ipMonotonicLine));
    // NEOTKO_MULTIPASS_TAG_END
    
    def = this->add("outer_wall_line_width", coFloatOrPercent);
    def->label = L("Outer wall");
    def->category = L("Quality");
    def->tooltip = L("Line width of outer wall. If expressed as a %, it will be computed over the nozzle diameter.");
    def->sidetext = L("mm or %");
    def->ratio_over = "nozzle_diameter";
    def->min = 0;
    def->max = 1000;
    def->max_literal = 10;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloatOrPercent(0., false));

    def = this->add("outer_wall_speed", coFloats);
    def->label = L("Outer wall");
    def->category = L("Speed");
    def->tooltip = L("Speed of outer wall which is outermost and visible. "
                     "It's used to be slower than inner wall speed to get better quality.");
    def->sidetext = "mm/s";	// milimeters per second, don't need translation
    def->min = 1;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 60. });

    def = this->add("small_perimeter_speed", coFloatsOrPercents);
    def->label = L("Small perimeters");
    def->category = L("Speed");
    def->tooltip = L("This separate setting will affect the speed of perimeters having radius <= small_perimeter_threshold "
                   "(usually holes). If expressed as percentage (for example: 80%) it will be calculated "
                   "on the outer wall speed setting above. Set to zero for auto.");
    def->sidetext = L("mm/s or %");
    def->ratio_over = "outer_wall_speed";
    def->min = 1;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloatsOrPercents { FloatOrPercent{50., true} });

    def = this->add("small_perimeter_threshold", coFloats);
    def->label = L("Small perimeters threshold");
    def->category = L("Speed");
    def->tooltip = L("This sets the threshold for small perimeter length. Default threshold is 0mm.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 0. });

    def = this->add("wall_sequence", coEnum);
    def->label = L("Walls printing order");
    def->category = L("Quality");
    def->tooltip = L("Print sequence of the internal (inner) and external (outer) walls.\n\n"
                     "Use Inner/Outer for best overhangs. This is because the overhanging walls can adhere to a neighbouring perimeter while printing. "
                     "However, this option results in slightly reduced surface quality as the external perimeter is deformed by being squashed to the internal perimeter.\n\n"
                     "Use Inner/Outer/Inner for the best external surface finish and dimensional accuracy as the external wall is printed undisturbed from an internal perimeter. "
                     "However, overhang performance will reduce as there is no internal perimeter to print the external wall against. "
                     "This option requires a minimum of 3 walls to be effective as it prints the internal walls from the 3rd perimeter onwards first, "
                     "then the external perimeter and, finally, the first internal perimeter. "
                     "This option is recommended against the Outer/Inner option in most cases.\n\n"
                     "Use Outer/Inner for the same external wall quality and dimensional accuracy benefits of Inner/Outer/Inner option. "
                     "However, the z seams will appear less consistent as the first extrusion of a new layer starts on a visible surface.\n\n ");
    def->enum_keys_map = &ConfigOptionEnum<WallSequence>::get_enum_values();
    def->enum_values.push_back("inner wall/outer wall");
    def->enum_values.push_back("outer wall/inner wall");
    def->enum_values.push_back("inner-outer-inner wall");
    def->enum_labels.push_back(L("Inner/Outer"));
    def->enum_labels.push_back(L("Outer/Inner"));
    def->enum_labels.push_back(L("Inner/Outer/Inner"));
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionEnum<WallSequence>(WallSequence::InnerOuter));

    def = this->add("is_infill_first",coBool);
    def->label    = L("Print infill first");
    def->tooltip  = L("Order of wall/infill. When the tickbox is unchecked the walls are printed first, which works best in most cases.\n\nPrinting infill first may help with extreme overhangs as the walls have the neighbouring infill to adhere to. However, the infill will slightly push out the printed walls where it is attached to them, resulting in a worse external surface finish. It can also cause the infill to shine through the external surfaces of the part.");
    def->category = L("Quality");
    def->mode     = comAdvanced;
    def->set_default_value(new ConfigOptionBool{false});

    def = this->add("wall_direction", coEnum);
    def->label = L("Wall loop direction");
    def->category = L("Quality");
    def->tooltip = L("The direction which the wall loops are extruded when looking down from the top.\n\nBy default all walls are extruded in counter-clockwise, unless Reverse on even is enabled. Set this to any option other than Auto will force the wall direction regardless of the Reverse on even.\n\nThis option will be disabled if spiral vase mode is enabled.");
    def->enum_keys_map = &ConfigOptionEnum<WallDirection>::get_enum_values();
    def->enum_values.push_back("auto");
    def->enum_values.push_back("ccw");
    def->enum_values.push_back("cw");
    def->enum_labels.push_back(L("Auto"));
    def->enum_labels.push_back(L("Counter clockwise"));
    def->enum_labels.push_back(L("Clockwise"));
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionEnum<WallDirection>(WallDirection::Auto));

    def = this->add("extruder", coInt);
    def->gui_type = ConfigOptionDef::GUIType::i_enum_open;
    def->label = L("Extruder");
    def->category = L("Extruders");
    //def->tooltip = L("The extruder to use (unless more specific extruder settings are specified). "
    //               "This value overrides perimeter and infill extruders, but not the support extruders.");
    def->min = 0;  // 0 = inherit defaults
    def->enum_labels.push_back(L("default"));  // override label for item 0
    def->enum_labels.push_back("1");
    def->enum_labels.push_back("2");
    def->enum_labels.push_back("3");
    def->enum_labels.push_back("4");
    def->enum_labels.push_back("5");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt{0});

    def = this->add("extruder_clearance_height_to_rod", coFloat);
    def->label = L("Height to rod");
    def->tooltip = L("Distance of the nozzle tip to the lower rod. "
        "Used for collision avoidance in by-object printing.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(40));

    // BBS
    def = this->add("extruder_clearance_height_to_lid", coFloat);
    def->label = L("Height to lid");
    def->tooltip = L("Distance of the nozzle tip to the lid. "
        "Used for collision avoidance in by-object printing.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(120));

    def = this->add("extruder_clearance_radius", coFloat);
    def->label = L("Radius");
    def->tooltip = L("Clearance radius around extruder. Used for collision avoidance in by-object printing.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(40));

    def = this->add("nozzle_height", coFloat);
    def->label = L("Nozzle height");
    def->tooltip = L("The height of nozzle tip.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min = 0;
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionFloat(2.5));

    def          = this->add("bed_mesh_min", coPoint);
    def->label   = L("Bed mesh min");
    def->tooltip = L(
        "This option sets the min point for the allowed bed mesh area. Due to the probe's XY offset, most printers are unable to probe the "
        "entire bed. To ensure the probe point does not go outside the bed area, the minimum and maximum points of the bed mesh should be "
        "set appropriately. Snapmaker Orca ensures that adaptive_bed_mesh_min/adaptive_bed_mesh_max values do not exceed these min/max "
        "points. This information can usually be obtained from your printer manufacturer. The default setting is (-99999, -99999), which "
        "means there are no limits, thus allowing probing across the entire bed.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionPoint(Vec2d(-99999, -99999)));

    def          = this->add("bed_mesh_max", coPoint);
    def->label   = L("Bed mesh max");
    def->tooltip = L(
        "This option sets the max point for the allowed bed mesh area. Due to the probe's XY offset, most printers are unable to probe the "
        "entire bed. To ensure the probe point does not go outside the bed area, the minimum and maximum points of the bed mesh should be "
        "set appropriately. Snapmaker_Orca ensures that adaptive_bed_mesh_min/adaptive_bed_mesh_max values do not exceed these min/max "
        "points. This information can usually be obtained from your printer manufacturer. The default setting is (99999, 99999), which "
        "means there are no limits, thus allowing probing across the entire bed.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionPoint(Vec2d(99999, 99999)));

    def          = this->add("bed_mesh_probe_distance", coPoint);
    def->label   = L("Probe point distance");
    def->tooltip = L("This option sets the preferred distance between probe points (grid size) for the X and Y directions, with the "
                     "default being 50mm for both X and Y.");
    def->min     = 0;
    def->sidetext = "mm";	// milimeters, don't need translation
    def->mode    = comAdvanced;
    def->set_default_value(new ConfigOptionPoint(Vec2d(50, 50)));

    def          = this->add("adaptive_bed_mesh_margin", coFloat);
    def->label   = L("Mesh margin");
    def->tooltip = L("This option determines the additional distance by which the adaptive bed mesh area should be expanded in the XY directions.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->mode    = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0));

    def = this->add("extruder_colour", coStrings);
    def->label = L("Extruder Color");
    def->tooltip = L("Only used as a visual help on UI.");
    def->gui_type = ConfigOptionDef::GUIType::color;
    // Empty string means no color assigned yet.
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionStrings { "" });

    def = this->add("extruder_offset", coPoints);
    def->label = L("Extruder offset");
    //def->tooltip = L("If your firmware doesn't handle the extruder displacement you need the G-code "
    //               "to take it into account. This option lets you specify the displacement of each extruder "
    //               "with respect to the first one. It expects positive coordinates (they will be subtracted "
    //               "from the XY coordinate).");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionPoints { Vec2d(0,0) });

    def = this->add("filament_flow_ratio", coFloats);
    def->label = L("Flow ratio");
    def->tooltip = L("The material may have volumetric change after switching between molten and crystalline states. "
                     "This setting changes all extrusion flow of this filament in G-code proportionally. "
                     "The recommended value range is between 0.95 and 1.05. "
                     "You may be able to tune this value to get a nice flat surface if there is slight overflow or underflow.");
    def->min = 0;
    def->max = 2;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 1. });

    def = this->add("print_flow_ratio", coFloat);
    def->label = L("Flow ratio");
    def->tooltip = L("The material may have volumetric change after switching between molten and crystalline states. "
                     "This setting changes all extrusion flow of this filament in G-code proportionally. "
                     "The recommended value range is between 0.95 and 1.05. "
                     "You may be able to tune this value to get a nice flat surface if there is slight overflow or underflow."
                     "\n\nThe final object flow ratio is this value multiplied by the filament flow ratio.");
    def->mode = comAdvanced;
    def->max = 2;
    def->min = 0.01;
    def->set_default_value(new ConfigOptionFloat(1));

    def = this->add("enable_pressure_advance", coBools);
    def->label = L("Enable pressure advance");
    def->tooltip = L("Enable pressure advance, auto calibration result will be overwritten once enabled.");
    def->set_default_value(new ConfigOptionBools{ false });

    def = this->add("pressure_advance", coFloats);
    def->label = L("Pressure advance");
    def->tooltip = L("Pressure advance (Klipper) AKA Linear advance factor (Marlin).");
    def->max = 2;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 0.02 });
    
    // Orca: Adaptive pressure advance option and calibration values
    def = this->add("adaptive_pressure_advance", coBools);
    def->label = L("Enable adaptive pressure advance (beta)");
    // xgettext:no-c-format, no-boost-format
    def->tooltip = L("With increasing print speeds (and hence increasing volumetric flow through the nozzle) and increasing accelerations, "
                     "it has been observed that the effective PA value typically decreases. "
                     "This means that a single PA value is not always 100% optimal for all features and a compromise value is usually used "
                     "that does not cause too much bulging on features with lower flow speed and accelerations while also not causing gaps on faster features.\n\n"
                     "This feature aims to address this limitation by modeling the response of your printer's extrusion system depending "
                     "on the volumetric flow speed and acceleration it is printing at. Internally, it generates a fitted model that can extrapolate the needed pressure "
                     "advance for any given volumetric flow speed and acceleration, which is then emitted to the printer depending on the current print conditions.\n\n"
                     "When enabled, the pressure advance value above is overridden. However, a reasonable default value above is "
                     "strongly recommended to act as a fallback and for when tool changing.\n\n");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBools{ false });

    // Orca: Adaptive pressure advance option and calibration values
    def = this->add("adaptive_pressure_advance_model", coStrings);
    def->label = L("Adaptive pressure advance measurements (beta)");
    // xgettext:no-c-format, no-boost-format
    def->tooltip = L("Add sets of pressure advance (PA) values, the volumetric flow speeds and accelerations they were measured at, separated by a comma. "
                     "One set of values per line. For example\n"
                     "0.04,3.96,3000\n0.033,3.96,10000\n0.029,7.91,3000\n0.026,7.91,10000\n\n"
                     "How to calibrate:\n"
                     "1. Run the pressure advance test for at least 3 speeds per acceleration value. It is recommended that the test is run "
                     "for at least the speed of the external perimeters, the speed of the internal perimeters and the fastest feature "
                     "print speed in your profile (usually its the sparse or solid infill). Then run them for the same speeds for the slowest and fastest print accelerations, "
                     "and no faster than the recommended maximum acceleration as given by the Klipper input shaper\n"
                     "2. Take note of the optimal PA value for each volumetric flow speed and acceleration. You can find the flow number by selecting "
                     "flow from the color scheme drop down and move the horizontal slider over the PA pattern lines. The number should be visible "
                     "at the bottom of the page. The ideal PA value should be decreasing the higher the volumetric flow is. "
                     "If it is not, confirm that your extruder is functioning correctly. The slower and with less acceleration you print, "
                     "the larger the range of acceptable PA values. If no difference is visible, use the PA value from the faster test\n"
                     "3. Enter the triplets of PA values, Flow and Accelerations in the text box here and save your filament profile");
    def->mode = comAdvanced;
    //def->gui_flags = "serialized";
    def->multiline = true;
    def->full_width = true;
    def->height = 15;
    def->set_default_value(new ConfigOptionStrings{"0,0,0\n0,0,0"});
    
    // xgettext:no-c-format, no-boost-format
    def = this->add("adaptive_pressure_advance_overhangs", coBools);
    def->label = L("Enable adaptive pressure advance for overhangs (beta)");
    def->tooltip = L("Enable adaptive PA for overhangs as well as when flow changes within the same feature. This is an experimental option, "
                     "as if the PA profile is not set accurately, it will cause uniformity issues on the external surfaces before and after overhangs.\n");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBools{ false });

    def = this->add("adaptive_pressure_advance_bridges", coFloats);
    def->label = L("Pressure advance for bridges");
    def->tooltip = L("Pressure advance value for bridges. Set to 0 to disable.\n\n"
                     "A lower PA value when printing bridges helps reduce the appearance of slight under extrusion immediately after bridges. "
                     "This is caused by the pressure drop in the nozzle when printing in the air and a lower PA helps counteract this.");
    def->max = 2;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 0.0 });

    def = this->add("line_width", coFloatOrPercent);
    def->label = L("Default");
    def->category = L("Quality");
    def->tooltip = L("Default line width if other line widths are set to 0. If expressed as a %, it will be computed over the nozzle diameter.");
    def->sidetext = L("mm or %");
    def->ratio_over = "nozzle_diameter";
    def->min = 0;
    def->max = 1000;
    def->max_literal = 10;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloatOrPercent(0, false));

    def = this->add("reduce_fan_stop_start_freq", coBools);
    def->label = L("Keep fan always on");
    def->tooltip = L("Enabling this setting means that the part cooling fan will never stop completely "
                     "and will run at least at minimum speed to reduce the frequency of starting and stopping.");
    def->set_default_value(new ConfigOptionBools { false });

    def = this->add("dont_slow_down_outer_wall", coBools);
    def->label = L("Don't slow down outer walls");
    def->tooltip = L("If enabled, this setting will ensure external perimeters are not slowed down to meet the minimum layer time. "
                     "This is particularly helpful in the below scenarios:\n"
                     "1. To avoid changes in shine when printing glossy filaments\n"
                     "2. To avoid changes in external wall speed which may create slight wall artifacts that appear like Z banding\n"
                     "3. To avoid printing at speeds which cause VFAs (fine artifacts) on the external walls");
    def->set_default_value(new ConfigOptionBools { false });

    def = this->add("fan_cooling_layer_time", coFloats);
    def->label = L("Layer time");
    def->tooltip = L("Part cooling fan will be enabled for layers of which estimated time is shorter than this value. "
                     "Fan speed is interpolated between the minimum and maximum fan speeds according to layer printing time.");
    def->sidetext = "s";	// seconds, don't need translation
    def->min = 0;
    def->max = 1000;
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionFloats{ 60.0f });

    def           = this->add("default_filament_colour", coStrings);
    def->label    = L("Default color");
    def->tooltip  = L("Default filament color.\n"
                      "Right click to reset value to system default.");
    def->gui_type = ConfigOptionDef::GUIType::color;
    def->mode     = comAdvanced;
    def->set_default_value(new ConfigOptionStrings{""});

    def = this->add("filament_colour", coStrings);
    def->label = L("Color");
    def->tooltip = L("Only used as a visual help on UI.");
    def->gui_type = ConfigOptionDef::GUIType::color;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionStrings{ "#F2754E" });

    def = this->add("filament_multi_colors", coStrings);
    def->label = L("Filament multi colors");
    def->tooltip = L("Serialized filament color sequence. Multiple colors are separated by '|'.");
    def->mode = comAdvanced;
    def->cli = ConfigOptionDef::nocli;
    def->set_default_value(new ConfigOptionStrings{ "" });

    def = this->add("filament_colour_mode", coInts);
    def->label = L("Filament color display mode");
    def->tooltip = L("Filament color display mode: 0 for split colors, 1 for vertical gradient.");
    def->mode = comAdvanced;
    def->cli = ConfigOptionDef::nocli;
    def->min = 0;
    def->max = 1;
    def->set_default_value(new ConfigOptionInts{ 0 });

    def           = this->add("thumb0", coStrings);
    def->label    = L("small thumb");
    def->tooltip  = L("first small thumb");
    def->mode     = comSimple;
    def->set_default_value(new ConfigOptionString{""});

    def          = this->add("thumb1", coStrings);
    def->label   = L("big thumb");
    def->tooltip = L("first big thumb");
    def->mode    = comSimple;
    def->set_default_value(new ConfigOptionString{""});

    // PS
    def = this->add("filament_notes", coStrings);
    def->label = L("Filament notes");
    def->tooltip = L("You can put your notes regarding the filament here.");
    def->multiline = true;
    def->full_width = true;
    def->height = 13;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionStrings { "" });

    //bbs
    def          = this->add("required_nozzle_HRC", coInts);
    def->label   = L("Required nozzle HRC");
    def->tooltip = L("Minimum HRC of nozzle required to print the filament. Zero means no checking of nozzle's HRC.");
    def->min     = 0;
    def->max     = 500;
    def->mode    = comDevelop;
    def->set_default_value(new ConfigOptionInts{0});

    def = this->add("filament_max_volumetric_speed", coFloats);
    def->label = L("Max volumetric speed");
    def->tooltip = L("This setting stands for how much volume of filament can be melted and extruded per second. "
                     "Printing speed is limited by max volumetric speed, in case of too high and unreasonable speed setting. "
                     "Can't be zero.");
    def->sidetext = u8"mm³/s";	// cubic milimeters per second, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 2. });

    def = this->add("machine_load_filament_time", coFloat);
    def->label = L("Filament load time");
    def->tooltip = L("Time to load new filament when switch filament. It's usually applicable for single-extruder multi-material machines. "
                     "For tool changers or multi-tool machines, it's typically 0. For statistics only.");
    def->sidetext = "s";	// seconds, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.0));

    def = this->add("machine_unload_filament_time", coFloat);
    def->label = L("Filament unload time");
    def->tooltip = L("Time to unload old filament when switch filament. It's usually applicable for single-extruder multi-material machines. "
                     "For tool changers or multi-tool machines, it's typically 0. For statistics only.");
    def->sidetext = "s";	// seconds, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.0));

    def = this->add("machine_tool_change_time", coFloat);
    def->label = L("Tool change time");
    def->tooltip = L("Time taken to switch tools. It's usually applicable for tool changers or multi-tool machines. "
                     "For single-extruder multi-material machines, it's typically 0. For statistics only.");
    def->sidetext = "s";	// seconds, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat { 0. });

    def = this->add("tool_change_temprature_wait", coBool);
    def->label = L("Wait for the temperature when changing tools");
    def->tooltip = L("It will use the M109 instead of M104 T[target] after changing tools if this is set to true");
    def->mode    = comAdvanced;
    def->set_default_value(new ConfigOptionBool(true));


    def = this->add("filament_diameter", coFloats);
    def->label = L("Diameter");
    def->tooltip = L("Filament diameter is used to calculate extrusion in G-code, so it is important and should be accurate.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min = 0;
    def->set_default_value(new ConfigOptionFloats { 1.75 });

    /*
        Large format printers with print volumes in the order of 1m^3 generally use pellets for printing.
        The overall tech is very similar to FDM printing. 
        It is FDM printing, but instead of filaments, it uses pellets.

        The difference here is that where filaments have a filament_diameter that is used to calculate 
        the volume of filament ingested, pellets have a particular flow_coefficient that is empirically 
        devised for that particular pellet.

        pellet_flow_coefficient is basically a measure of the packing density of a particular pellet.
        Shape, material and density of an individual pellet will determine the packing density and
        the only thing that matters for 3d printing is how much of that pellet material is extruded by 
        one turn of whatever feeding mehcanism/gear your printer uses. You can emperically derive that
        for your own pellets for a particular printer model.

        We are translating the pellet_flow_coefficient into filament_diameter so that everything works just like it 
        does already with very minor adjustments.

        filament_diameter = sqrt( (4 * pellet_flow_coefficient) / PI )

        sqrt just makes the relationship between flow_coefficient and volume linear.

        higher packing density -> more material extruded by single turn -> higher pellet_flow_coefficient -> treated as if a filament of larger diameter is being used
        All other calculations remain the same for slicing.
    */

    def = this->add("pellet_flow_coefficient", coFloats);
    def->label = L("Pellet flow coefficient");
    def->tooltip = L("Pellet flow coefficient is empirically derived and allows for volume calculation for pellet printers.\n\nInternally it is converted to filament_diameter. All other volume calculations remain the same.\n\nfilament_diameter = sqrt( (4 * pellet_flow_coefficient) / PI )");
    def->min = 0;
    def->set_default_value(new ConfigOptionFloats{ 0.4157 });

    def = this->add("filament_shrink", coPercents);
    def->label = L("Shrinkage (XY)");
    // xgettext:no-c-format, no-boost-format
    def->tooltip = L("Enter the shrinkage percentage that the filament will get after cooling (94% if you measure 94mm instead of 100mm)."
        " The part will be scaled in xy to compensate."
        " Only the filament used for the perimeter is taken into account."
        "\nBe sure to allow enough space between objects, as this compensation is done after the checks.");
    def->sidetext = "%";
    def->ratio_over = "";
    def->min = 10;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionPercents{ 100 });
    
    def = this->add("filament_shrinkage_compensation_z", coPercents);
    def->label = L("Shrinkage (Z)");
    // xgettext:no-c-format, no-boost-format
    def->tooltip = L("Enter the shrinkage percentage that the filament will get after cooling (94% if you measure 94mm instead of 100mm)."
        " The part will be scaled in Z to compensate.");
    def->sidetext = "%";
    def->ratio_over = "";
    def->min = 10;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionPercents{ 100 });

    def = this->add("filament_loading_speed", coFloats);
    def->label = L("Loading speed");
    def->tooltip = L("Speed used for loading the filament on the wipe tower.");
    def->sidetext = "mm/s";	// milimeters per second, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 28. });

    def = this->add("filament_loading_speed_start", coFloats);
    def->label = L("Loading speed at the start");
    def->tooltip = L("Speed used at the very beginning of loading phase.");
    def->sidetext = "mm/s";	// milimeters per second, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 3. });

    def = this->add("filament_unloading_speed", coFloats);
    def->label = L("Unloading speed");
    def->tooltip = L("Speed used for unloading the filament on the wipe tower (does not affect "
                      "initial part of unloading just after ramming).");
    def->sidetext = "mm/s";	// milimeters per second, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 90. });

    def = this->add("filament_unloading_speed_start", coFloats);
    def->label = L("Unloading speed at the start");
    def->tooltip = L("Speed used for unloading the tip of the filament immediately after ramming.");
    def->sidetext = "mm/s";	// milimeters per second, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 100. });

    def = this->add("filament_toolchange_delay", coFloats);
    def->label = L("Delay after unloading");
    def->tooltip = L("Time to wait after the filament is unloaded. "
                   "May help to get reliable tool changes with flexible materials "
                   "that may need more time to shrink to original dimensions.");
    def->sidetext = "s";	// seconds, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 0. });

    def = this->add("filament_cooling_moves", coInts);
    def->label = L("Number of cooling moves");
    def->tooltip = L("Filament is cooled by being moved back and forth in the "
                   "cooling tubes. Specify desired number of these moves.");
    def->max = 0;
    def->max = 20;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInts { 4 });

    def = this->add("filament_stamping_loading_speed", coFloats);
    def->label = L("Stamping loading speed");
    def->tooltip = L("Speed used for stamping.");
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 0. });

    def = this->add("filament_stamping_distance", coFloats);
    def->label = L("Stamping distance measured from the center of the cooling tube");
    def->tooltip = L("If set to non-zero value, filament is moved toward the nozzle between the individual cooling moves (\"stamping\"). "
                     "This option configures how long this movement should be before the filament is retracted again.");
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 0. });

    def = this->add("filament_tower_interface_pre_extrusion_dist", coFloats);
    def->label = L("Interface layer pre-extrusion distance");
    def->tooltip = L("Pre-extrusion distance for prime tower interface layer (where different materials meet).");
    def->sidetext = L("mm");
    def->min = 0;
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionFloats { 10. });

    def = this->add("filament_tower_interface_pre_extrusion_length", coFloats);
    def->label = L("Interface layer pre-extrusion length");
    def->tooltip = L("Pre-extrusion length for prime tower interface layer (where different materials meet).");
    def->sidetext = L("mm");
    def->min = 0;
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionFloats { 0. });

    def = this->add("filament_tower_interface_print_temp", coInts);
    def->label = L("Interface layer print temperature");
    def->tooltip = L("Print temperature for prime tower interface layer (where different materials meet). If set to -1, use max recommended nozzle temperature.");
    def->sidetext = L("°C");
    def->min = -1;
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionInts { -1 });

    def = this->add("filament_cooling_initial_speed", coFloats);
    def->label = L("Speed of the first cooling move");
    def->tooltip = L("Cooling moves are gradually accelerating beginning at this speed.");
    def->sidetext = "mm/s";	// milimeters per second, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 2.2 });

    def = this->add("filament_minimal_purge_on_wipe_tower", coFloats);
    def->label = L("Minimal purge on wipe tower");
    def->tooltip = L("After a tool change, the exact position of the newly loaded filament inside "
                     "the nozzle may not be known, and the filament pressure is likely not yet stable. "
                     "Before purging the print head into an infill or a sacrificial object, Snapmaker Orca will always prime "
                     "this amount of material into the wipe tower to produce successive infill or sacrificial object extrusions reliably.");
    def->sidetext = u8"mm³";	// cubic milimeters, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 15. });

    def = this->add("filament_cooling_final_speed", coFloats);
    def->label = L("Speed of the last cooling move");
    def->tooltip = L("Cooling moves are gradually accelerating towards this speed.");
    def->sidetext = "mm/s";	// milimeters per second, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 3.4 });

    def = this->add("filament_ramming_parameters", coStrings);
    def->label = L("Ramming parameters");
    def->tooltip = L("This string is edited by RammingDialog and contains ramming specific parameters.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionStrings { "120 100 6.6 6.8 7.2 7.6 7.9 8.2 8.7 9.4 9.9 10.0|"
       " 0.05 6.6 0.45 6.8 0.95 7.8 1.45 8.3 1.95 9.7 2.45 10 2.95 7.6 3.45 7.6 3.95 7.6 4.45 7.6 4.95 7.6" });

    def = this->add("filament_multitool_ramming", coBools);
    def->label = L("Enable ramming for multi-tool setups");
    def->tooltip = L("Perform ramming when using multi-tool printer (i.e. when the 'Single Extruder Multimaterial' in Printer Settings is unchecked). "
                     "When checked, a small amount of filament is rapidly extruded on the wipe tower just before the tool change. "
                     "This option is only used when the wipe tower is enabled.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBools { false });

    def = this->add("filament_multitool_ramming_volume", coFloats);
    def->label = L("Multi-tool ramming volume");
    def->tooltip = L("The volume to be rammed before the tool change.");
    def->sidetext = u8"mm³";	// cubic milimeters, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 10. });

    def = this->add("filament_multitool_ramming_flow", coFloats);
    def->label = L("Multi-tool ramming flow");
    def->tooltip = L("Flow used for ramming the filament before the tool change.");
    def->sidetext = u8"mm³/s";	// cubic milimeters per second, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 10. });
    
    def = this->add("filament_density", coFloats);
    def->label = L("Density");
    def->tooltip = L("Filament density. For statistics only.");
    def->sidetext = u8"g/cm³";	// grams per cubic milimeter, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 0. });

    def = this->add("filament_type", coStrings);
    def->label = L("Type");
    def->tooltip = L("The material type of filament.");
    def->gui_type = ConfigOptionDef::GUIType::f_enum_open;
    def->gui_flags = "show_value";

    def->enum_values.push_back("ABS");
    def->enum_values.push_back("ABS-GF");
    def->enum_values.push_back("ASA");
    def->enum_values.push_back("ASA-Aero");
    def->enum_values.push_back("BVOH");
    def->enum_values.push_back("PCTG");
    def->enum_values.push_back("EVA");
    def->enum_values.push_back("FLEX");
    def->enum_values.push_back("HIPS");
    def->enum_values.push_back("PA");
    def->enum_values.push_back("PA-CF");
    def->enum_values.push_back("PA-GF");
    def->enum_values.push_back("PA6-CF");
    def->enum_values.push_back("PA11-CF");
    def->enum_values.push_back("PC");
    def->enum_values.push_back("PC-CF");
    def->enum_values.push_back("PCTG");
    def->enum_values.push_back("PE");
    def->enum_values.push_back("PE-CF");
    def->enum_values.push_back("PET-CF");
    def->enum_values.push_back("PETG");
    def->enum_values.push_back("PETG-CF");
    def->enum_values.push_back("PETG-CF10");
    def->enum_values.push_back("PETG-GF");
    def->enum_values.push_back("PHA");
    def->enum_values.push_back("PLA");
    def->enum_values.push_back("PLA-AERO");
    def->enum_values.push_back("PLA-CF");
    def->enum_values.push_back("PP");
    def->enum_values.push_back("PP-CF");
    def->enum_values.push_back("PP-GF");
    def->enum_values.push_back("PPA-CF");
    def->enum_values.push_back("PPA-GF");
    def->enum_values.push_back("PPS");
    def->enum_values.push_back("PPS-CF");
    def->enum_values.push_back("PVA");
    def->enum_values.push_back("PVB");
    def->enum_values.push_back("SBS");
    def->enum_values.push_back("TPU");
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionStrings { "PLA" });

    def = this->add("filament_soluble", coBools);
    def->label = L("Soluble material");
    def->tooltip = L("Soluble material is commonly used to print supports and support interfaces.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBools { false });

    def = this->add("filament_is_support", coBools);
    def->label = L("Support material");
    def->tooltip = L("Support material is commonly used to print supports and support interfaces.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBools { false });

    def          = this->add("filament_is_high_temperature", coBools);
    def->label   = L("Is high-temperature filament");
    def->tooltip = L("Indicates whether this is a high-temperature filament that requires elevated printing temperatures.");
    def->mode    = comSimple;
    def->set_default_value(new ConfigOptionBools{false});

    // BBS
    def = this->add("temperature_vitrification", coInts);
    def->label = L("Softening temperature");
    def->tooltip = L("The material softens at this temperature, so when the bed temperature is equal to or greater than this, "
                     "it's highly recommended to open the front door and/or remove the upper glass to avoid clogging.");
    def->sidetext = u8"\u2103" /* °C */;	// degrees Celsius, don't need translation
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionInts{ 100 });

    def = this->add("filament_cost", coFloats);
    def->label = L("Price");
    def->tooltip = L("Filament price. For statistics only.");
    def->sidetext = L("money/kg");
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 0. });

    def = this->add("filament_settings_id", coStrings);
    def->set_default_value(new ConfigOptionStrings { "" });
    //BBS: open this option to command line
    //def->cli = ConfigOptionDef::nocli;

    def = this->add("filament_ids", coStrings);
    def->set_default_value(new ConfigOptionStrings());
    def->cli = ConfigOptionDef::nocli;

    def = this->add("filament_vendor", coStrings);
    def->label = L("Vendor");
    def->tooltip = L("Vendor of filament. For show only.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionStrings{L("(Undefined)")});
    def->cli = ConfigOptionDef::nocli;

    def = this->add("infill_direction", coFloat);
    def->label = L("Sparse infill direction");
    def->category = L("Strength");
    def->tooltip = L("Angle for sparse infill pattern, which controls the start or main direction of line.");
    def->sidetext = "°";	// degrees, don't need translation
    def->min = 0;
    def->max = 360;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(45));

    def = this->add("solid_infill_direction", coFloat);
    def->label = L("Solid infill direction");
    def->category = L("Strength");
    def->tooltip = L("Angle for solid infill pattern, which controls the start or main direction of line.");
    def->sidetext = "°";	// degrees, don't need translation
    def->min = 0;
    def->max = 360;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(45));

    def = this->add("sparse_infill_density", coPercent);
    def->label = L("Sparse infill density");
    def->category = L("Strength");
    // xgettext:no-c-format, no-boost-format
    def->tooltip = L("Density of internal sparse infill, 100% turns all sparse infill into solid infill and internal solid infill pattern will be used.");
    def->sidetext = "%";
    def->min = 0;
    def->max = 100;
    def->set_default_value(new ConfigOptionPercent(20));
        
    def           = this->add("align_infill_direction_to_model", coBool);
    def->label    = L("Align infill direction to model");
    def->category = L("Strength");
    def->tooltip  = L("Aligns infill and surface fill directions to follow the model's orientation on the build plate. When enabled, fill directions rotate with the model to maintain optimal strength characteristics.");
    def->mode     = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def           = this->add("extra_solid_infills", coString);
    def->label    = L("Insert solid layers");
    def->category = L("Strength");
    def->tooltip  = L("Insert solid infill at specific layers. Use N to insert every Nth layer, N#K to insert K consecutive solid layers every N layers (K is optional, e.g. '5#' equals '5#1'), or a comma-separated list (e.g. 1,7,9) to insert at explicit layers. Layers are 1-based.");
    def->mode     = comAdvanced;
    def->set_default_value(new ConfigOptionString());


    // Infill multiline
    def             = this->add("fill_multiline", coInt);
    def->label      = L("Fill Multiline");
    def->tooltip    = L("Using multiple lines for the infill pattern, if supported by infill pattern.");
    def->min = 1;
    def->max = 5; // Maximum number of lines for infill pattern
    def->set_default_value(new ConfigOptionInt(1));

    def = this->add("sparse_infill_pattern", coEnum);
    def->label = L("Sparse infill pattern");
    def->category = L("Strength");
    def->tooltip = L("Line pattern for internal sparse infill.");
    def->enum_keys_map = &ConfigOptionEnum<InfillPattern>::get_enum_values();
    def->enum_values.push_back("rectilinear");
    def->enum_values.push_back("alignedrectilinear");
    def->enum_values.push_back("zigzag");
    def->enum_values.push_back("crosszag");
    def->enum_values.push_back("lockedzag");
    def->enum_values.push_back("line");
    def->enum_values.push_back("grid");
    def->enum_values.push_back("triangles");
    def->enum_values.push_back("tri-hexagon");
    def->enum_values.push_back("cubic");
    def->enum_values.push_back("adaptivecubic");
    def->enum_values.push_back("quartercubic");
    def->enum_values.push_back("supportcubic");
    def->enum_values.push_back("lightning");
    def->enum_values.push_back("honeycomb");
    def->enum_values.push_back("3dhoneycomb");
    def->enum_values.push_back("lateral-honeycomb");
    def->enum_values.push_back("lateral-lattice");
    def->enum_values.push_back("crosshatch");
    def->enum_values.push_back("tpmsd");
    def->enum_values.push_back("tpmsfk");
    def->enum_values.push_back("gyroid");
    def->enum_values.push_back("concentric");
    def->enum_values.push_back("hilbertcurve");
    def->enum_values.push_back("archimedeanchords");
    def->enum_values.push_back("octagramspiral");
    def->enum_labels.push_back(L("Rectilinear"));
    def->enum_labels.push_back(L("Aligned Rectilinear"));
    def->enum_labels.push_back(L("Zig Zag"));
    def->enum_labels.push_back(L("Cross Zag"));
    def->enum_labels.push_back(L("Locked Zag"));
    def->enum_labels.push_back(L("Line"));
    def->enum_labels.push_back(L("Grid"));
    def->enum_labels.push_back(L("Triangles"));
    def->enum_labels.push_back(L("Tri-hexagon"));
    def->enum_labels.push_back(L("Cubic"));
    def->enum_labels.push_back(L("Adaptive Cubic"));
    def->enum_labels.push_back(L("Quarter Cubic"));
    def->enum_labels.push_back(L("Support Cubic"));
    def->enum_labels.push_back(L("Lightning"));
    def->enum_labels.push_back(L("Honeycomb"));
    def->enum_labels.push_back(L("3D Honeycomb"));
    def->enum_labels.push_back(L("Lateral Honeycomb"));
    def->enum_labels.push_back(L("Lateral Lattice"));
    def->enum_labels.push_back(L("Cross Hatch"));
    def->enum_labels.push_back(L("TPMS-D"));
    def->enum_labels.push_back(L("TPMS-FK"));
    def->enum_labels.push_back(L("Gyroid"));
    def->enum_labels.push_back(L("Concentric"));
    def->enum_labels.push_back(L("Hilbert Curve"));
    def->enum_labels.push_back(L("Archimedean Chords"));
    def->enum_labels.push_back(L("Octagram Spiral"));
    def->set_default_value(new ConfigOptionEnum<InfillPattern>(ipCrossHatch));

    def           = this->add("lateral_lattice_angle_1", coFloat);
    def->label    = L("Lateral lattice angle 1");
    def->category = L("Strength");
    def->tooltip  = L("The angle of the first set of Lateral lattice elements in the Z direction. Zero is vertical.");
    def->sidetext = "°";	// degrees, don't need translation
    def->min      = -75;
    def->max      = 75;
    def->mode     = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(-45));

    def           = this->add("lateral_lattice_angle_2", coFloat);
    def->label    = L("Lateral lattice angle 2");
    def->category = L("Strength");
    def->tooltip  = L("The angle of the second set of Lateral lattice elements in the Z direction. Zero is vertical.");
    def->sidetext = "°";	// degrees, don't need translation
    def->min      = -75;
    def->max      = 75;
    def->mode     = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(45));

    def           = this->add("infill_overhang_angle", coFloat);
    def->label    = L("Infill overhang angle");
    def->category = L("Strength");
    def->tooltip  = L("The angle of the infill angled lines. 60° will result in a pure honeycomb.");
    def->sidetext = "°";	// degrees, don't need translation
    def->min      = 15;
    def->max      = 75;
    def->mode     = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(60));

    auto def_infill_anchor_min = def = this->add("infill_anchor", coFloatOrPercent);
    def->label = L("Sparse infill anchor length");
    def->category = L("Strength");
    def->tooltip = L("Connect an infill line to an internal perimeter with a short segment of an additional perimeter. "
                     "If expressed as percentage (example: 15%) it is calculated over infill extrusion width. "
                     "Snapmaker Orca tries to connect two close infill lines to a short perimeter segment. If no such perimeter segment "
                     "shorter than infill_anchor_max is found, the infill line is connected to a perimeter segment at just one side "
                     "and the length of the perimeter segment taken is limited to this parameter, but no longer than anchor_length_max.\n"
                     "Set this parameter to zero to disable anchoring perimeters connected to a single infill line.");
    def->sidetext = L("mm or %");
    def->ratio_over = "sparse_infill_line_width";
    def->max_literal = 1000;
    def->gui_type = ConfigOptionDef::GUIType::f_enum_open;
    def->enum_values.push_back("0");
    def->enum_values.push_back("1");
    def->enum_values.push_back("2");
    def->enum_values.push_back("5");
    def->enum_values.push_back("10");
    def->enum_values.push_back("1000");
    def->enum_labels.push_back(L("0 (no open anchors)"));
    def->enum_labels.push_back("1 mm");
    def->enum_labels.push_back("2 mm");
    def->enum_labels.push_back("5 mm");
    def->enum_labels.push_back("10 mm");
    def->enum_labels.push_back(L("1000 (unlimited)"));
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloatOrPercent(400, true));

    def = this->add("infill_anchor_max", coFloatOrPercent);
    def->label = L("Maximum length of the infill anchor");
    def->category = L("Strength");
    def->tooltip = L("Connect an infill line to an internal perimeter with a short segment of an additional perimeter. "
                     "If expressed as percentage (example: 15%) it is calculated over infill extrusion width. "
                     "Snapmaker Orca tries to connect two close infill lines to a short perimeter segment. If no such perimeter segment "
                     "shorter than this parameter is found, the infill line is connected to a perimeter segment at just one side "
                     "and the length of the perimeter segment taken is limited to infill_anchor, but no longer than this parameter.\n"
                     "If set to 0, the old algorithm for infill connection will be used, it should create the same result as with 1000 & 0.");
    def->sidetext    = def_infill_anchor_min->sidetext;
    def->ratio_over  = def_infill_anchor_min->ratio_over;
    def->gui_type    = def_infill_anchor_min->gui_type;
    def->enum_values = def_infill_anchor_min->enum_values;
    def->max_literal = def_infill_anchor_min->max_literal;
    def->enum_labels.push_back(L("0 (Simple connect)"));
    def->enum_labels.push_back("1 mm");
    def->enum_labels.push_back("2 mm");
    def->enum_labels.push_back("5 mm");
    def->enum_labels.push_back("10 mm");
    def->enum_labels.push_back(L("1000 (unlimited)"));
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloatOrPercent(20, false));

    def = this->add("outer_wall_acceleration", coFloats);
    def->label = L("Outer wall");
    def->tooltip = L("Acceleration of outer walls.");
    def->sidetext = u8"mm/s²";	// milimeters per second per second, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 10000. });

    def = this->add("inner_wall_acceleration", coFloats);
    def->label = L("Inner wall");
    def->tooltip = L("Acceleration of inner walls.");
    def->sidetext = u8"mm/s²";	// milimeters per second per second, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 10000. });

    def = this->add("travel_acceleration", coFloats);
    def->label = L("Travel");
    def->tooltip = L("Acceleration of travel moves.");
    def->sidetext = u8"mm/s²";	// milimeters per second per second, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 10000. });

    def = this->add("top_surface_acceleration", coFloats);
    def->label = L("Top surface");
    def->tooltip = L("Acceleration of top surface infill. Using a lower value may improve top surface quality.");
    def->sidetext = u8"mm/s²";	// milimeters per second per second, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 500. });

    def = this->add("outer_wall_acceleration", coFloats);
    def->label = L("Outer wall");
    def->tooltip = L("Acceleration of outer wall. Using a lower value can improve quality.");
    def->sidetext = u8"mm/s²";	// milimeters per second per second, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 500. });

    def = this->add("bridge_acceleration", coFloatsOrPercents);
    def->label = L("Bridge");
    def->tooltip = L("Acceleration of bridges. If the value is expressed as a percentage (e.g. 50%), it will be calculated based on the outer wall acceleration.");
    def->sidetext = L("mm/s² or %");
    def->min = 0;
    def->mode = comAdvanced;
    def->ratio_over = "outer_wall_acceleration";
    def->set_default_value(new ConfigOptionFloatsOrPercents { FloatOrPercent{50., true} });

    def = this->add("sparse_infill_acceleration", coFloatsOrPercents);
    def->label = L("Sparse infill");
    def->tooltip = L("Acceleration of sparse infill. If the value is expressed as a percentage (e.g. 100%), it will be calculated based on the default acceleration.");
    def->sidetext = L("mm/s² or %");
    def->min = 0;
    def->mode = comAdvanced;
    def->ratio_over = "default_acceleration";
    def->set_default_value(new ConfigOptionFloatsOrPercents { FloatOrPercent{100., true} });

    def = this->add("internal_solid_infill_acceleration", coFloatsOrPercents);
    def->label = L("Internal solid infill");
    def->tooltip = L("Acceleration of internal solid infill. If the value is expressed as a percentage (e.g. 100%), it will be calculated based on the default acceleration.");
    def->sidetext = L("mm/s² or %");
    def->min = 0;
    def->mode = comAdvanced;
    def->ratio_over = "default_acceleration";
    def->set_default_value(new ConfigOptionFloatsOrPercents { FloatOrPercent{100., true} });

    def = this->add("initial_layer_acceleration", coFloats);
    def->label = L("Initial layer");
    def->tooltip = L("Acceleration of initial layer. Using a lower value can improve build plate adhesion.");
    def->sidetext = u8"mm/s²";	// milimeters per second per second, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 300. });

    def = this->add("first_layer_travel_acceleration", coFloatOrPercent);
    def->label = L("First layer travel");
    def->tooltip = L("Acceleration of travel moves on the first layer. If expressed as a percentage it will be calculated based on the travel acceleration. A value of 0 means the printer will use its firmware default.");
    def->sidetext = L("mm/s² or %");
    def->ratio_over = "travel_acceleration";
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloatOrPercent {100., true});

        def = this->add("accel_to_decel_enable", coBools);
    def->label = L("Enable accel_to_decel");
    def->tooltip = L("Klipper's max_accel_to_decel will be adjusted automatically.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBools{ true });

    def = this->add("accel_to_decel_factor", coPercents);
    def->label = L("accel_to_decel");
    def->tooltip = L("Klipper's max_accel_to_decel will be adjusted to this %% of acceleration.");
    def->sidetext = "%";
    def->min = 1;
    def->max = 100;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionPercents { 50. });
    
    def = this->add("default_jerk", coFloats);
    def->label = L("Default");
    def->tooltip = L("Default jerk.");
    def->sidetext = "mm/s";	// milimeters per second, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 0. });

    def = this->add("default_junction_deviation", coFloats);
    def->label = L("Junction Deviation");
    def->tooltip = L("Marlin Firmware Junction Deviation (replaces the traditional XY Jerk setting).");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 0. });

    def = this->add("outer_wall_jerk", coFloats);
    def->label = L("Outer wall");
    def->tooltip = L("Jerk of outer walls.");
    def->sidetext = "mm/s";	// milimeters per second, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 9. });

    def = this->add("inner_wall_jerk", coFloats);
    def->label = L("Inner wall");
    def->tooltip = L("Jerk of inner walls.");
    def->sidetext = "mm/s";	// milimeters per second, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 9. });

    def = this->add("top_surface_jerk", coFloats);
    def->label = L("Top surface");
    def->tooltip = L("Jerk for top surface.");
    def->sidetext = "mm/s";	// milimeters per second, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 9. });

    def = this->add("infill_jerk", coFloats);
    def->label = L("Infill");
    def->tooltip = L("Jerk for infill.");
    def->sidetext = "mm/s";	// milimeters per second, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 9. });

    def = this->add("initial_layer_jerk", coFloats);
    def->label = L("Initial layer");
    def->tooltip = L("Jerk for initial layer.");
    def->sidetext = "mm/s";	// milimeters per second, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 9. });

    def = this->add("travel_jerk", coFloats);
    def->label = L("Travel");
    def->tooltip = L("Jerk for travel.");
    def->sidetext = "mm/s";	// milimeters per second, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 12. });

    def = this->add("first_layer_travel_jerk", coFloatOrPercent);
    def->label = L("First layer travel");
    def->tooltip = L("Jerk of travel moves on the first layer. If expressed as a percentage it will be calculated based on the travel jerk. A value of 0 means the printer will use its firmware default.");
    def->sidetext = L("mm/s or %");
    def->ratio_over = "travel_jerk";
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloatOrPercent(100, true));

    def = this->add("initial_layer_line_width", coFloatOrPercent);
    def->label = L("Initial layer");
    def->category = L("Quality");
    def->tooltip = L("Line width of initial layer. If expressed as a %, it will be computed over the nozzle diameter.");
    def->sidetext = L("mm or %");
    def->ratio_over = "nozzle_diameter";
    def->min = 0;
    def->max = 1000;
    def->max_literal = 10;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloatOrPercent(0., false));


    def = this->add("initial_layer_print_height", coFloat);
    def->label = L("Initial layer height");
    def->category = L("Quality");
    def->tooltip = L("Height of initial layer. Making initial layer height to be thick slightly can improve build plate adhesion.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min = 0;
    def->set_default_value(new ConfigOptionFloat(0.2));

    //def = this->add("adaptive_layer_height", coBool);
    //def->label = L("Adaptive layer height");
    //def->category = L("Quality");
    //def->tooltip = L("Enabling this option means the height of every layer except the first will be automatically calculated "
    //    "during slicing according to the slope of the model’s surface.\n"
    //    "Note that this option only takes effect if no prime tower is generated in current plate.");
    //def->set_default_value(new ConfigOptionBool(0));

    def = this->add("initial_layer_speed", coFloats);
    def->label = L("Initial layer");
    def->tooltip = L("Speed of initial layer except the solid infill part.");
    def->sidetext = "mm/s";	// milimeters per second, don't need translation
    def->min = 1;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 30. });

    def = this->add("initial_layer_infill_speed", coFloats);
    def->label = L("Initial layer infill");
    def->tooltip = L("Speed of solid infill part of initial layer.");
    def->sidetext = "mm/s";	// milimeters per second, don't need translation
    def->min = 1;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 60. });

    def = this->add("initial_layer_travel_speed", coFloatsOrPercents);
    def->label = L("Initial layer travel speed");
    def->tooltip = L("Travel speed of initial layer.");
    def->category = L("Speed");
    def->sidetext = L("mm/s or %");
    def->ratio_over = "travel_speed";
    def->min = 1;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloatsOrPercents { FloatOrPercent{100., true} });

    def = this->add("slow_down_layers", coInts);
    def->label = L("Number of slow layers");
    def->tooltip = L("The first few layers are printed slower than normal. "
                     "The speed is gradually increased in a linear fashion over the specified number of layers.");
    def->category = L("Speed");
    def->sidetext = L("layers"); // ORCA add side text
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInts { 0 });

    def = this->add("nozzle_temperature_initial_layer", coInts);
    def->label = L("Initial layer");
    def->full_label = L("Initial layer nozzle temperature");
    def->tooltip = L("Nozzle temperature for printing initial layer when using this filament.");
    def->sidetext = u8"\u2103" /* °C */;	// degrees Celsius, don't need translation
    def->min = 0;
    def->max = max_temp;
    def->set_default_value(new ConfigOptionInts { 200 });

    def = this->add("full_fan_speed_layer", coInts);
    def->label = L("Full fan speed at layer");
    def->tooltip = L("Fan speed will be ramped up linearly from zero at layer \"close_fan_the_first_x_layers\" "
                  "to maximum at layer \"full_fan_speed_layer\". "
                  "\"full_fan_speed_layer\" will be ignored if lower than \"close_fan_the_first_x_layers\", in which case "
                  "the fan will be running at maximum allowed speed at layer \"close_fan_the_first_x_layers\" + 1.");
    def->sidetext = L("layer"); // ORCA add side text
    def->min = 0;
    def->max = 1000;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInts { 0 });
    
    def = this->add("support_material_interface_fan_speed", coInts);
    def->label = L("Support interface fan speed");
    def->tooltip = L("This part cooling fan speed is applied when printing support interfaces. Setting this parameter to a higher than regular speed "
                     "reduces the layer binding strength between supports and the supported part, making them easier to separate."
                    "\nSet to -1 to disable it."
                     "\nThis setting is overridden by disable_fan_first_layers.");
    def->sidetext = "%";
    def->min = -1;
    def->max = 100;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInts{ -1 });
    
    // ORCA: Add support for separate internal bridge fan speed control
    def = this->add("internal_bridge_fan_speed", coInts);
    def->label = L("Internal bridges fan speed");
    def->tooltip = L("The part cooling fan speed used for all internal bridges. Set to -1 to use the overhang fan speed settings instead.\n\n"
                     "Reducing the internal bridges fan speed, compared to your regular fan speed, can help reduce part warping due to excessive "
                     "cooling applied over a large surface for a prolonged period of time.");
    def->sidetext = "%";
    def->min = -1;
    def->max = 100;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInts{ -1 });
    
    def = this->add("ironing_fan_speed", coInts);
    def->label = L("Ironing fan speed");
    def->tooltip = L("This part cooling fan speed is applied when ironing. Setting this parameter to a lower than regular speed "
                     "reduces possible nozzle clogging due to the low volumetric flow rate, making the interface smoother."
                    "\nSet to -1 to disable it.");
    def->sidetext = "%";
    def->min = -1;
    def->max = 100;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInts{ -1 });

    def = this->add("fuzzy_skin", coEnum);
    def->label = L("Fuzzy Skin");
    def->category = L("Others");
    def->tooltip = L("Randomly jitter while printing the wall, so that the surface has a rough look. This setting controls "
                     "the fuzzy position.");
    def->enum_keys_map = &ConfigOptionEnum<FuzzySkinType>::get_enum_values();
    def->enum_values.push_back("none");
    def->enum_values.push_back("external");
    def->enum_values.push_back("all");
    def->enum_values.push_back("allwalls");
    def->enum_labels.push_back(L("None"));
    def->enum_labels.push_back(L("Contour"));
    def->enum_labels.push_back(L("Contour and hole"));
    def->enum_labels.push_back(L("All walls"));
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionEnum<FuzzySkinType>(FuzzySkinType::None));

    def = this->add("fuzzy_skin_thickness", coFloat);
    def->label = L("Fuzzy skin thickness");
    def->category = L("Others");
    def->tooltip = L("The width within which to jitter. It's advised to be below outer wall line width.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min = 0;
    def->max = 1;
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionFloat(0.2));

    def = this->add("fuzzy_skin_point_distance", coFloat);
    def->label = L("Fuzzy skin point distance");
    def->category = L("Others");
    def->tooltip = L("The average distance between the random points introduced on each line segment.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min = 0;
    def->max = 5;
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionFloat(0.3));

    def = this->add("fuzzy_skin_first_layer", coBool);
    def->label = L("Apply fuzzy skin to first layer");
    def->category = L("Others");
    def->tooltip = L("Whether to apply fuzzy skin on the first layer.");
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionBool(0));

    def = this->add("fuzzy_skin_mode", coEnum);
    def->label = L("Fuzzy skin generator mode");
    def->category = L("Others");
    def->tooltip = L("Fuzzy skin generation mode. Works only with Arachne!\n"
                     "Displacement: Сlassic mode when the pattern is formed by shifting the nozzle sideways from the original path.\n"
                     "Extrusion: The mode when the pattern formed by the amount of extruded plastic. "
                     "This is the fast and straight algorithm without unnecessary nozzle shake that gives a smooth pattern. "
                     "But it is more useful for forming loose walls in the entire they array.\n"
                     "Combined: Joint mode [Displacement] + [Extrusion]. The appearance of the walls is similar to [Displacement] Mode, but it leaves no pores between the perimeters.\n\n"
                     "Attention! The [Extrusion] and [Combined] modes works only the fuzzy_skin_thickness parameter not more than the thickness of printed loop. "
                     "At the same time, the width of the extrusion for a particular layer should also not be below a certain level. "
                     "It is usually equal 15-25%% of a layer height. Therefore, the maximum fuzzy skin thickness with a perimeter width of 0.4 mm and a layer height of 0.2 mm will be 0.4-(0.2*0.25)=±0.35mm! "
                     "If you enter a higher parameter than this, the error Flow::spacing() will displayed, and the model will not be sliced. You can choose this number until this error is repeated." );
    def->enum_keys_map = &ConfigOptionEnum<FuzzySkinMode>::get_enum_values();
    def->enum_values.push_back("displacement");
    def->enum_values.push_back("extrusion");
    def->enum_values.push_back("combined");
    def->enum_labels.push_back(L("Displacement"));
    def->enum_labels.push_back(L("Extrusion"));
    def->enum_labels.push_back(L("Combined"));
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionEnum<FuzzySkinMode>(FuzzySkinMode::Displacement));

    def = this->add("fuzzy_skin_noise_type", coEnum);
    def->label = L("Fuzzy skin noise type");
    def->category = L("Others");
    def->tooltip = L("Noise type to use for fuzzy skin generation:\n"
                     "Classic: Classic uniform random noise.\n"
                     "Perlin: Perlin noise, which gives a more consistent texture.\n"
                     "Billow: Similar to perlin noise, but clumpier.\n"
                     "Ridged Multifractal: Ridged noise with sharp, jagged features. Creates marble-like textures.\n"
                     "Voronoi: Divides the surface into voronoi cells, and displaces each one by a random amount. Creates a patchwork texture.");
    def->enum_keys_map = &ConfigOptionEnum<NoiseType>::get_enum_values();
    def->enum_values.push_back("classic");
    def->enum_values.push_back("perlin");
    def->enum_values.push_back("billow");
    def->enum_values.push_back("ridgedmulti");
    def->enum_values.push_back("voronoi");
    def->enum_labels.push_back(L("Classic"));
    def->enum_labels.push_back(L("Perlin"));
    def->enum_labels.push_back(L("Billow"));
    def->enum_labels.push_back(L("Ridged Multifractal"));
    def->enum_labels.push_back(L("Voronoi"));
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionEnum<NoiseType>(NoiseType::Classic));

    def = this->add("fuzzy_skin_scale", coFloat);
    def->label = L("Fuzzy skin feature size");
    def->category = L("Others");
    def->tooltip = L("The base size of the coherent noise features, in mm. Higher values will result in larger features.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min = 0.1;
    def->max = 500;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(1.0));

    def = this->add("fuzzy_skin_octaves", coInt);
    def->label = L("Fuzzy Skin Noise Octaves");
    def->category = L("Others");
    def->tooltip = L("The number of octaves of coherent noise to use. Higher values increase the detail of the noise, but also increase computation time.");
    def->min = 1;
    def->max = 10;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(4));

    def = this->add("fuzzy_skin_persistence", coFloat);
    def->label = L("Fuzzy skin noise persistence");
    def->category = L("Others");
    def->tooltip = L("The decay rate for higher octaves of the coherent noise. Lower values will result in smoother noise.");
    def->min = 0.01;
    def->max = 1;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.5));

    // NEOTKO_TEXTUREBUMP_TAG_START — deterministic image-driven relief (see docs/ATTRIBUTION_TEXTURE_BUMP.md)
    def = this->add("texture_bump", coEnum);
    def->label = L("Texture Bump");
    def->category = L("Others");
    def->tooltip = L("Apply a grayscale image as a deterministic relief (bump map) on the walls, instead of "
                     "random fuzzy skin noise. This setting controls which walls receive the relief.");
    def->enum_keys_map = &ConfigOptionEnum<TextureBumpType>::get_enum_values();
    // NEOTKO_TEXTUREBUMP_TAG -- design decision confirmed by real print test: External/All (only
    // the outer wall gets the bump, inner walls stay straight) are the exact shape of the bug
    // class closed in s181 (Bug 3) and remain inherently risky for print quality even after that
    // fix -- a wall that moves without its neighbors moving with it can create thin walls,
    // overhangs, or non-manifold gaps. AllWalls (every wall moves together) is the only option
    // confirmed safe. External/All are intentionally NOT offered here anymore -- s_keys_map_TextureBumpType
    // above is untouched, so old 3mf files that already saved "external"/"all" still deserialize
    // and slice correctly (should_apply_texture_bump() still handles all 4 enum values); this only
    // stops NEW selections through this dropdown.
    def->enum_values.push_back("none");
    def->enum_values.push_back("allwalls");
    def->enum_labels.push_back(L("None"));
    def->enum_labels.push_back(L("All walls"));
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionEnum<TextureBumpType>(TextureBumpType::None));

    def = this->add("texture_bump_image_path", coString);
    def->label = L("Texture image");
    def->category = L("Others");
    def->tooltip = L("Path to an 8-bit grayscale PNG used as the displacement map. Brighter pixels push the "
                     "wall outward, darker pixels push it inward.");
    def->gui_type = ConfigOptionDef::GUIType::one_string;
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionString(""));

    def = this->add("texture_bump_projection_mode", coEnum);
    def->label = L("Texture projection");
    def->category = L("Others");
    def->tooltip = L("How the flat image is projected onto the wall:\n"
                     "Planar: simple XY/XZ/YZ projection, best for mostly flat walls.\n"
                     "Cylindrical: wraps the image around the chosen axis by arc length, best for towers/cylinders.\n"
                     "Spherical: wraps the image around the chosen axis in both angle and polar angle, best for round objects.\n"
                     "Cubic: dominant-axis projection with a smooth blend at the face boundary, best for boxy objects.");
    def->enum_keys_map = &ConfigOptionEnum<TextureProjectionMode>::get_enum_values();
    def->enum_values.push_back("planar");
    def->enum_values.push_back("cylindrical");
    def->enum_values.push_back("spherical");
    def->enum_values.push_back("cubic");
    def->enum_labels.push_back(L("Planar"));
    def->enum_labels.push_back(L("Cylindrical"));
    def->enum_labels.push_back(L("Spherical"));
    def->enum_labels.push_back(L("Cubic"));
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionEnum<TextureProjectionMode>(TextureProjectionMode::Planar));

    def = this->add("texture_bump_axis", coEnum);
    def->label = L("Texture axis");
    def->category = L("Others");
    def->tooltip = L("Axis used by the Cylindrical and Spherical projections.");
    def->enum_keys_map = &ConfigOptionEnum<TextureProjectionAxis>::get_enum_values();
    def->enum_values.push_back("x");
    def->enum_values.push_back("y");
    def->enum_values.push_back("z");
    def->enum_labels.push_back(L("X"));
    def->enum_labels.push_back(L("Y"));
    def->enum_labels.push_back(L("Z"));
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionEnum<TextureProjectionAxis>(TextureProjectionAxis::Z));

    def = this->add("texture_bump_scale", coFloat);
    def->label = L("Texture scale");
    def->category = L("Others");
    def->tooltip = L("Physical size, in mm, covered by the full width/height of the texture image before it repeats.");
    def->sidetext = "mm";
    def->min = 0.1;
    def->max = 1000;
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionFloat(20.0));

    def = this->add("texture_bump_repeat_u", coInt);
    def->label = L("Texture horizontal repeat");
    def->category = L("Others");
    def->tooltip = L("How many times the texture image repeats horizontally around the wall's perimeter "
                      "(or around each face, for Cubic projection), independent of the vertical scale.");
    def->min = 1;
    def->max = 50;
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionInt(1));

    def = this->add("texture_bump_thickness", coFloat);
    def->label = L("Texture bump thickness");
    def->category = L("Others");
    def->tooltip = L("Maximum perpendicular displacement, in mm, applied at full-white/full-black texture value. "
                     "It's advised to be below the outer wall line width.");
    def->sidetext = "mm";
    def->min = 0;
    def->max = 2;
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionFloat(0.2));

    def = this->add("texture_bump_point_distance", coFloat);
    def->label = L("Texture bump point distance");
    def->category = L("Others");
    def->tooltip = L("The average distance between the sampled points introduced on each wall segment.");
    def->sidetext = "mm";
    def->min = 0.05;
    def->max = 5;
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionFloat(0.3));

    def = this->add("texture_bump_first_layer", coBool);
    def->label = L("Apply texture bump to first layer");
    def->category = L("Others");
    def->tooltip = L("Whether to apply the texture relief on the first layer.");
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("texture_bump_max_angle", coFloat);
    def->label = L("Texture bump max angle");
    def->category = L("Others");
    def->tooltip = L("Slope-limiter threshold. If the texture relief between two consecutive layers would imply "
                     "a wall angle steeper than this (an overhang the support generator can't see, because it "
                     "acts on the real mesh, not on this perturbed toolpath), the affected Z window is smoothed "
                     "with a localized blur, with a hard clamp as a fallback.");
    def->sidetext = "°";
    def->min = 5;
    def->max = 90;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(45.0));

    def = this->add("texture_bump_blur_strength", coFloat);
    def->label = L("Texture bump blur strength");
    def->category = L("Others");
    def->tooltip = L("How strongly the slope-limiter smooths a Z window that exceeds the max angle. 0 disables "
                     "the localized blur (only the hard clamp remains as a safety net); 1 is full strength.");
    def->min = 0;
    def->max = 1;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(1.0));
    // NEOTKO_TEXTUREBUMP_TAG_END

    // NEOTKO_NEOSTITCH_TAG_START — Z-Stitch Interlock (docs/FUTURE/NEOSTITCH_PLAN.md). Mechanical
    // layer-to-layer interlock: the target wall alternates NOTCH (moves inward) and FILL (widens,
    // outer edge anchored) segments, phase-flipped every other layer so a fill always lands on the
    // notch left one layer below -- Z is never touched (unlike "brick layers", which shift Z by
    // half a layer; see plan §0 for the explicit distinction).
    def = this->add("neostitch", coEnum);
    def->label = L("NeoStitch Interlock");
    def->category = L("Strength");
    def->tooltip = L("Adds a mechanical interlock between layers on the chosen wall, without ever moving in Z: "
                     "the wall alternates small inward notches with widened fill segments, phase-shifted every "
                     "other layer so each fill plugs the notch left by the layer below. This setting controls "
                     "which wall receives the effect.");
    def->enum_keys_map = &ConfigOptionEnum<NeoStitchTarget>::get_enum_values();
    def->enum_values.push_back("disabled");
    def->enum_values.push_back("outermost");
    def->enum_values.push_back("second");
    def->enum_values.push_back("third");
    def->enum_values.push_back("innermost");
    def->enum_labels.push_back(L("Disabled"));
    def->enum_labels.push_back(L("Outermost wall"));
    def->enum_labels.push_back(L("Second wall"));
    def->enum_labels.push_back(L("Third wall"));
    def->enum_labels.push_back(L("Innermost wall"));
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionEnum<NeoStitchTarget>(NeoStitchTarget::Disabled));

    def = this->add("neostitch_depth", coFloat);
    def->label = L("Stitch depth");
    def->category = L("Strength");
    def->tooltip = L("How far the notch reaches inward, in mm. Also sets the fill's target width delta at "
                     "100%% flow (added cross-section == removed cross-section). 0 = auto, matches this "
                     "object's own Inner wall line width.");
    def->sidetext = "mm";
    def->min = 0;
    def->max = 1;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.0));

    def = this->add("neostitch_flat_length", coFloat);
    def->label = L("Stitch length");
    def->category = L("Strength");
    def->tooltip = L("Plateau length of one notch/fill event, in mm.");
    def->sidetext = "mm";
    def->min = 0;
    def->max = 20;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(3.0));

    def = this->add("neostitch_ramp_length", coFloat);
    def->label = L("Ramp length");
    def->category = L("Strength");
    def->tooltip = L("Lead-in/lead-out length either side of the plateau, in mm. Longer ramps mean fewer, "
                     "gentler direction changes (less speed impact); shorter ramps mean a sharper notch/fill.");
    def->sidetext = "mm";
    def->min = 0.1;
    def->max = 10;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(1.0));

    def = this->add("neostitch_period", coFloat);
    def->label = L("Stitch period");
    def->category = L("Strength");
    def->tooltip = L("Nominal spacing, in mm, between one notch/fill event and the next around the wall.");
    def->sidetext = "mm";
    def->min = 1;
    def->max = 100;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(10.0));

    def = this->add("neostitch_flow", coPercent);
    def->label = L("Stitch flow");
    def->category = L("Strength");
    def->tooltip = L("Percentage of the auto-derived fill width delta actually applied. 100%% conserves volume "
                     "exactly (added cross-section == the notch's removed cross-section).");
    def->sidetext = "%";
    def->min = 0;
    def->max = 100;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionPercent(100));

    def = this->add("neostitch_skip_layers", coInt);
    def->label = L("Skip bottom layers");
    def->category = L("Strength");
    def->tooltip = L("Extra layers to skip above the first non-bottom layer before the interlock starts "
                     "(on top of the layer immediately above the first layer, which is always skipped).");
    def->min = 0;
    def->max = 100;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(3));

    // NEOTKO_NEOSTITCH_TAG — F2b (plan §5.3): "real drop" recipe, added on top of the already-shipped
    // F1/F2 mechanism. Precedent for the fill actually bridging into the notch void: PathBlend Full
    // (this fork, print-validated) already demonstrates contained extrusion dropping into an exact
    // gap -- the two knobs below reproduce that recipe (containment + reduced speed).
    def = this->add("neostitch_fill_margin", coFloat);
    def->label = L("Fill margin");
    def->category = L("Strength");
    def->tooltip = L("Shrinks the fill event by this much per side relative to the notch it plugs, in mm, "
                     "so the bead is contained inside the notch void instead of bridging across its "
                     "shoulders. 0 = fill the same length as the notch (bridges instead of dropping in).");
    def->sidetext = "mm";
    def->min = 0;
    def->max = 10;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(1.0));

    def = this->add("neostitch_fill_speed", coFloatOrPercent);
    def->label = L("Fill speed");
    def->category = L("Strength");
    def->tooltip = L("Speed of the fill segments only, as a percentage of the wall's own speed (or an "
                     "absolute mm/s value). Printing fill segments slower helps the extra material "
                     "actually drop into the notch void below instead of just bulging outward -- 75%% "
                     "(not 50%%) is enough in practice because pressure advance regulates over a "
                     "non-constant flow here, not a steady extra rate.");
    def->sidetext = "% or mm/s";
    def->ratio_over = "inner_wall_speed";
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloatOrPercent(75, true));
    // NEOTKO_NEOSTITCH_TAG_END

    // NEOTKO_ZBUMP_TAG_START — Top Surface Z relief (own module, Feature/ZBump/). Independent
    // domain from Texture Bump above: this modulates Z (top-fill height), not XY (wall
    // displacement). See docs/WIP/ZBUMP_TOP_SURFACE_PLAN.md.
    def = this->add("zbump_enabled", coBool);
    def->label = L("Z Bump (Top Surface)");
    def->category = L("Others");
    def->tooltip = L("Apply a grayscale image as a deterministic Z relief on the top surface fill "
                     "(gated to a true top, i.e. no layers above).");
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("zbump_image_path", coString);
    def->label = L("Z Bump image");
    def->category = L("Others");
    def->tooltip = L("Path to an 8-bit grayscale PNG used as the top-surface height map. Brighter pixels "
                     "raise the surface, darker pixels leave it at nominal Z.");
    def->gui_type = ConfigOptionDef::GUIType::one_string;
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionString(""));

    def = this->add("zbump_thickness", coFloat);
    def->label = L("Z Bump height");
    def->category = L("Others");
    def->tooltip = L("Maximum Z displacement, in mm, applied at full-white texture value.");
    def->sidetext = "mm";
    def->min = 0;
    def->max = 5;
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionFloat(0.4));

    def = this->add("zbump_scale", coFloat);
    def->label = L("Z Bump scale");
    def->category = L("Others");
    def->tooltip = L("Physical size, in mm, covered by the full width/height of the height map image "
                     "before it repeats.");
    def->sidetext = "mm";
    def->min = 0.1;
    def->max = 1000;
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionFloat(20.0));

    def = this->add("zbump_repeat", coInt);
    def->label = L("Z Bump repeat");
    def->category = L("Others");
    def->tooltip = L("How many times the height map image repeats across the top surface.");
    def->min = 1;
    def->max = 50;
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionInt(1));

    def = this->add("zbump_offset_x", coFloat);
    def->label = L("Z Bump offset X");
    def->category = L("Others");
    def->tooltip = L("Shifts the height map's tiling phase in X, in mm, to line the pattern up with a "
                     "specific spot on the top surface.");
    def->sidetext = "mm";
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.0));

    def = this->add("zbump_offset_y", coFloat);
    def->label = L("Z Bump offset Y");
    def->category = L("Others");
    def->tooltip = L("Shifts the height map's tiling phase in Y, in mm, to line the pattern up with a "
                     "specific spot on the top surface.");
    def->sidetext = "mm";
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.0));

    def = this->add("zbump_edge_margin", coFloat);
    def->label = L("Z Bump edge ramp");
    def->category = L("Others");
    def->tooltip = L("Margin, in mm, from the top surface's own contour over which the bump ramps "
                     "smoothly from 0 (at the contour, flush with the wall) to full height. Keeps the "
                     "wall itself unaware this feature exists.");
    def->sidetext = "mm";
    def->min = 0;
    def->max = 20;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(3.0));

    def = this->add("zbump_max_slope", coFloat);
    def->label = L("Z Bump max slope");
    def->category = L("Others");
    def->tooltip = L("Slope limiter: maximum mm of Z change allowed per mm of XY travel. The height map "
                     "is pre-blurred so no scanline needs a steeper local slope than this, avoiding "
                     "gaps or dragging from abrupt jumps.");
    def->min = 0.01;
    def->max = 10;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.5));

    def = this->add("zbump_first_layer", coBool);
    def->label = L("Apply Z Bump to first layer");
    def->category = L("Others");
    def->tooltip = L("Whether to apply the Z relief when the top surface itself is the first layer.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("zbump_relief_segment", coFloat);
    def->label = L("Z Bump relief segment length");
    def->category = L("Others");
    def->tooltip = L("Length, in mm, of the sub-segments each top-fill line is split into for point-by-point "
                     "Z sampling. Shorter segments follow the height map more closely (a real 2D relief) at "
                     "the cost of more, smaller G-code moves; longer segments approach one Z per line.");
    def->sidetext = "mm";
    def->min = 0.1;
    def->max = 20;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(1.0));

    def = this->add("zbump_max_passes", coInt);
    def->label = L("Z Bump reinforcement passes");
    def->category = L("Others");
    def->tooltip = L("Number of stacked print passes for the Z relief. 1 = today's behaviour (a single "
                     "continuous pass, height silently limited only by print physics, not enforced). "
                     "Values above 1 print additional passes on top of the previous one, each capped to a "
                     "physically safe single-pass height (~0.8x nozzle diameter minus layer height), only "
                     "in the areas that still need more height -- lets total relief exceed what one pass "
                     "can safely achieve. Costs extra retraction/travel per isolated area needing "
                     "reinforcement, more so for fine, high-frequency images.");
    def->min = 1;
    def->max = 10;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(1));
    // NEOTKO_ZBUMP_TAG_END

    def = this->add("filter_out_gap_fill", coFloat);
    def->label = L("Filter out tiny gaps");
    def->category = L("Layers and Perimeters");
    def->tooltip = L("Don't print gap fill with a length is smaller than the threshold specified (in mm). This setting applies to top, "
                     "bottom and solid infill and, if using the classic perimeter generator, to wall gap fill.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0));
    
    def = this->add("gap_infill_speed", coFloats);
    def->label = L("Gap infill");
    def->category = L("Speed");
    def->tooltip = L("Speed of gap infill. Gap usually has irregular line width and should be printed more slowly.");
    def->sidetext = "mm/s";	// milimeters per second, don't need translation
    def->min = 1;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 30. });

    // BBS
    def          = this->add("precise_z_height", coBool);
    def->label   = L("Precise Z height");
    def->tooltip = L("Enable this to get precise z height of object after slicing. "
                     "It will get the precise object height by fine-tuning the layer heights of the last few layers. "
                     "Note that this is an experimental parameter.");
    def->mode    = comAdvanced;
    def->set_default_value(new ConfigOptionBool(0));

    // BBS
    def = this->add("enable_arc_fitting", coBool);
    def->label = L("Arc fitting");
    def->tooltip = L("Enable this to get a G-code file which has G2 and G3 moves. "
                     "The fitting tolerance is same as the resolution.\n\n"
                     "Note: For Klipper machines, this option is recommended to be disabled. Klipper does not benefit from "
                     "arc commands as these are split again into line segments by the firmware. This results in a reduction "
                     "in surface quality as line segments are converted to arcs by the slicer and then back to line segments "
                     "by the firmware.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(0));
    // BBS
    def = this->add("gcode_add_line_number", coBool);
    def->label = L("Add line number");
    def->tooltip = L("Enable this to add line number(Nx) at the beginning of each G-code line.");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionBool(0));

    // BBS
    def = this->add("scan_first_layer", coBool);
    def->label = L("Scan first layer");
    def->tooltip = L("Enable this to enable the camera on printer to check the quality of first layer.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));


    //BBS
    // def = this->add("spaghetti_detector", coBool);
    // def->label = L("Enable spaghetti detector");
    // def->tooltip = L("Enable the camera on printer to check spaghetti.");
    // def->mode = comSimple;
    // def->set_default_value(new ConfigOptionBool(false));

    def = this->add("nozzle_type", coEnum);
    def->label = L("Nozzle type");
    def->tooltip = L("The metallic material of nozzle. This determines the abrasive resistance of nozzle, and "
                     "what kind of filament can be printed.");
    def->enum_keys_map = &ConfigOptionEnum<NozzleType>::get_enum_values();
    def->enum_values.push_back("undefine");
    def->enum_values.push_back("hardened_steel");
    def->enum_values.push_back("stainless_steel");
    def->enum_values.push_back("brass");
    def->enum_labels.push_back(L("Undefine"));
    def->enum_labels.push_back(L("Hardened steel"));
    def->enum_labels.push_back(L("Stainless steel"));
    def->enum_labels.push_back(L("Brass"));
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionEnum<NozzleType>(ntUndefine));


    def                = this->add("nozzle_hrc", coInt);
    def->label         = L("Nozzle HRC");
    def->tooltip       = L("The nozzle's hardness. Zero means no checking for nozzle's hardness during slicing.");
    def->sidetext      = L("HRC");
    def->min           = 0;
    def->max           = 500;
    def->mode          = comDevelop;
    def->set_default_value(new ConfigOptionInt{0});

    def = this->add("printer_structure", coEnum);
    def->label = L("Printer structure");
    def->tooltip = L("The physical arrangement and components of a printing device.");
    def->enum_keys_map = &ConfigOptionEnum<PrinterStructure>::get_enum_values();
    def->enum_values.push_back("undefine");
    def->enum_values.push_back("corexy");
    def->enum_values.push_back("i3");
    def->enum_values.push_back("hbot");
    def->enum_values.push_back("delta");
    def->enum_labels.push_back(L("Undefine"));
    def->enum_labels.push_back(L("CoreXY"));
    def->enum_labels.push_back(L("I3"));
    def->enum_labels.push_back(L("Hbot"));
    def->enum_labels.push_back(L("Delta"));
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionEnum<PrinterStructure>(psUndefine));

    def = this->add("best_object_pos", coPoint);
    def->label = L("Best object position");
    def->tooltip = L("Best auto arranging position in range [0,1] w.r.t. bed shape.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionPoint(Vec2d(0.5, 0.5)));

    def = this->add("auxiliary_fan", coBool);
    def->label = L("Auxiliary part cooling fan");
    def->tooltip = L("Enable this option if machine has auxiliary part cooling fan. G-code command: M106 P2 S(0-255).");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("fan_speedup_time", coFloat);
	// Label is set in Tab.cpp in the Line object.
    //def->label = L("Fan speed-up time");
    def->tooltip = L("Start the fan this number of seconds earlier than its target start time (you can use fractional seconds)."
        " It assumes infinite acceleration for this time estimation, and will only take into account G1 and G0 moves (arc fitting"
        " is unsupported)."
        "\nIt won't move fan commands from custom G-code (they act as a sort of 'barrier')."
        "\nIt won't move fan commands into the start G-code if the 'only custom start G-code' is activated."
        "\nUse 0 to deactivate.");
    def->sidetext = "s";	// seconds, don't need translation
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0));

    def = this->add("fan_speedup_overhangs", coBool);
    def->label = L("Only overhangs");
    def->tooltip = L("Will only take into account the delay for the cooling of overhangs.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(true));

    def = this->add("fan_kickstart", coFloat);
    def->label = L("Fan kick-start time");
    def->tooltip = L("Emit a max fan speed command for this amount of seconds before reducing to target speed to kick-start the cooling fan."
                    "\nThis is useful for fans where a low PWM/power may be insufficient to get the fan started spinning from a stop, or to "
                    "get the fan up to speed faster."
                    "\nSet to 0 to deactivate.");
    def->sidetext = "s";	// seconds, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0));


    def = this->add("time_cost", coFloat);
    def->label = L("Time cost");
    def->tooltip = L("The printer cost per hour.");
    def->sidetext = L("money/h");
    def->min     = 0;
    def->mode    = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0));

    // Orca: may remove this option later
    def =this->add("support_chamber_temp_control",coBool);
    def->label=L("Support control chamber temperature");
    def->tooltip=L("This option is enabled if machine support controlling chamber temperature\nG-code command: M141 S(0-255)");
    def->mode=comDevelop;
    def->set_default_value(new ConfigOptionBool(true));
    def->readonly=false;

    def =this->add("support_air_filtration",coBool);
    def->label=L("Support air filtration");
    def->tooltip=L("Enable this if printer support air filtration\nG-code command: M106 P3 S(0-255)");
    def->mode=comDevelop;
    def->set_default_value(new ConfigOptionBool(true));

    def = this->add("gcode_flavor", coEnum);
    def->label = L("G-code flavor");
    def->tooltip = L("What kind of G-code the printer is compatible with.");
    def->enum_keys_map = &ConfigOptionEnum<GCodeFlavor>::get_enum_values();
    def->enum_values.push_back("marlin");
    def->enum_values.push_back("klipper");
    def->enum_values.push_back("reprapfirmware");
    //def->enum_values.push_back("repetier");
    //def->enum_values.push_back("teacup");
    //def->enum_values.push_back("makerware");
    def->enum_values.push_back("marlin2");
    //def->enum_values.push_back("sailfish");
    //def->enum_values.push_back("mach3");
    //def->enum_values.push_back("machinekit");
    //def->enum_values.push_back("smoothie");
    //def->enum_values.push_back("no-extrusion");
    def->enum_labels.push_back("Marlin(legacy)");
    def->enum_labels.push_back(L("Klipper"));
    def->enum_labels.push_back("RepRapFirmware");
    //def->enum_labels.push_back("RepRap/Sprinter");
    //def->enum_labels.push_back("Repetier");
    //def->enum_labels.push_back("Teacup");
    //def->enum_labels.push_back("MakerWare (MakerBot)");
    def->enum_labels.push_back("Marlin 2");
    //def->enum_labels.push_back("Sailfish (MakerBot)");
    //def->enum_labels.push_back("Mach3/LinuxCNC");
    //def->enum_labels.push_back("Machinekit");
    //def->enum_labels.push_back("Smoothie");
    //def->enum_labels.push_back(L("No extrusion"));
    def->mode = comAdvanced;
    def->readonly = false;
    def->set_default_value(new ConfigOptionEnum<GCodeFlavor>(gcfMarlinLegacy));

    def          = this->add("pellet_modded_printer", coBool);
    def->label   = L("Pellet Modded Printer");
    def->tooltip = L("Enable this option if your printer uses pellets instead of filaments.");
    def->mode    = comSimple;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("support_multi_bed_types", coBool);
    def->label = L("Support multi bed types");
    def->tooltip = L("Enable this option if you want to use multiple bed types.");
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("gcode_label_objects", coBool);
    def->label = L("Label objects");
    def->tooltip = L("Enable this to add comments into the G-code labeling print moves with what object they belong to,"
                   " which is useful for the Octoprint CancelObject plugin. This settings is NOT compatible with "
                   "Single Extruder Multi Material setup and Wipe into Object / Wipe into Infill.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(1));

    def = this->add("exclude_object", coBool);
    def->label = L("Exclude objects");
    def->tooltip = L("Enable this option to add EXCLUDE OBJECT command in G-code.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("gcode_comments", coBool);
    def->label = L("Verbose G-code");
    def->tooltip = L("Enable this to get a commented G-code file, with each line explained by a descriptive text. "
                   "If you print from SD card, the additional weight of the file could make your firmware "
                   "slow down.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(0));
    
    //BBS
    def = this->add("infill_combination", coBool);
    def->label = L("Infill combination");
    def->category = L("Strength");
    def->tooltip = L("Automatically Combine sparse infill of several layers to print together to reduce time. Wall is still printed "
                     "with original layer height.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def           = this->add("infill_shift_step", coFloat);
    def->label    = L("Infill shift step");
    def->category = L("Strength");
    def->tooltip  = L("This parameter adds a slight displacement to each layer of infill to create a cross texture.");
    def->sidetext = L("mm");
    def->min      = 0;
    def->max      = 10;
    def->mode     = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.4));

    //Orca
    def           = this->add("sparse_infill_rotate_template", coString);
    def->label    = L("Sparse infill rotation template");
    def->category = L("Strength");
    def->tooltip  = L("Rotate the sparse infill direction per layer using a template of angles. "
                      "Enter comma-separated degrees (e.g., '0,30,60,90'). "
                      "Angles are applied in order by layer and repeat when the list ends. "
                      "Advanced syntax is supported: '+5' rotates +5° every layer; '+5#5' rotates +5° every 5 layers. See the Wiki for details. "
                      "When a template is set, the standard infill direction setting is ignored. "
                      "Note: some infill patterns (e.g., Gyroid) control rotation themselves; use with care.");
    def->sidetext = L("°");
    def->mode     = comAdvanced;
    def->set_default_value(new ConfigOptionString(""));

    //Orca
    def           = this->add("solid_infill_rotate_template", coString);
    def->label    = L("Solid infill rotation template");
    def->category = L("Strength");
    def->tooltip  = L("This parameter adds a rotation of solid infill direction to each layer according to the specified template. "
                      "The template is a comma-separated list of angles in degrees, e.g. '0,90'. "
                      "The first angle is applied to the first layer, the second angle to the second layer, and so on. "
                      "If there are more layers than angles, the angles will be repeated. Note that not all solid infill patterns support rotation.");
    def->sidetext = "°";	// degrees, don't need translation
    def->mode     = comAdvanced;
    def->set_default_value(new ConfigOptionString(""));

    def           = this->add("skeleton_infill_density", coPercent);
    def->label    = L("Skeleton infill density");
    def->category = L("Strength");
    def->tooltip  = L("The remaining part of the model contour after removing a certain depth from the surface is called the skeleton. "
                      "This parameter is used to adjust the density of this section. "
                      "When two regions have the same sparse infill settings but different skeleton densities, their skeleton areas will develop overlapping sections. "
                      "Default is as same as infill density.");
    def->sidetext = "%";
    def->min      = 0;
    def->max      = 100;
    def->mode     = comAdvanced;
    def->set_default_value(new ConfigOptionPercent(25));

    def           = this->add("skin_infill_density", coPercent);
    def->label    = L("Skin infill density");
    def->category = L("Strength");
    def->tooltip  = L("The portion of the model's outer surface within a certain depth range is called the skin. "
                      "This parameter is used to adjust the density of this section. "
                      "When two regions have the same sparse infill settings but different skin densities, this area will not be split into two separate regions. "
                      "Default is as same as infill density.");
    def->sidetext = "%";
    def->min  = 0;
    def->max  = 100;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionPercent(25));

    def           = this->add("skin_infill_depth", coFloat);
    def->label    = L("Skin infill depth");
    def->category = L("Strength");
    def->tooltip  = L("The parameter sets the depth of skin.");
    def->sidetext = L("mm");
    def->min      = 0;
    def->max      = 100;
    def->mode     = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(2.0));

    def           = this->add("infill_lock_depth", coFloat);
    def->label    = L("Infill lock depth");
    def->category = L("Strength");
    def->tooltip  = L("The parameter sets the overlapping depth between the interior and skin.");
    def->sidetext = L("mm");
    def->min      = 0;
    def->max      = 100;
    def->mode     = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(1.0));

    def           = this->add("skin_infill_line_width", coFloatOrPercent);
    def->label    = L("Skin line width");
    def->category = L("Strength");
    def->tooltip  = L("Adjust the line width of the selected skin paths.");
    def->sidetext = L("mm");
    def->ratio_over = "nozzle_diameter";
    def->min      = 0;
    def->mode     = comAdvanced;
    def->set_default_value(new ConfigOptionFloatOrPercent(100, true));

    def           = this->add("skeleton_infill_line_width", coFloatOrPercent);
    def->label    = L("Skeleton line width");
    def->category = L("Strength");
    def->tooltip  = L("Adjust the line width of the selected skeleton paths.");
    def->sidetext = L("mm");
    def->ratio_over = "nozzle_diameter";
    def->min      = 0;
    def->mode     = comAdvanced;
    def->set_default_value(new ConfigOptionFloatOrPercent(100, true));

    def           = this->add("symmetric_infill_y_axis", coBool);
    def->label    = L("Symmetric infill Y axis");
    def->category = L("Strength");
    def->tooltip  = L("If the model has two parts that are symmetric about the Y axis,"
                      " and you want these parts to have symmetric textures, please click this option on one of the parts.");
    def->mode     = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    // Orca: max layer height for combined infill
    def = this->add("infill_combination_max_layer_height", coFloatOrPercent);
    def->label = L("Infill combination - Max layer height");
    def->category = L("Strength");
    def->tooltip = L("Maximum layer height for the combined sparse infill.\n\n"
                     "Set it to 0 or 100% to use the nozzle diameter (for maximum reduction in print time) or a value of ~80% to maximize sparse infill strength.\n\n"
                     "The number of layers over which infill is combined is derived by dividing this value with the layer height and rounded down to the nearest decimal.\n\n"
                     "Use either absolute mm values (eg. 0.32mm for a 0.4mm nozzle) or % values (eg 80%). This value must not be larger "
                     "than the nozzle diameter.");
    def->sidetext = L("mm or %");
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloatOrPercent(100., true));

    def = this->add("sparse_infill_filament", coInt);
    def->gui_type = ConfigOptionDef::GUIType::i_enum_open;
    def->label = L("Infill");
    def->category = L("Extruders");
    def->tooltip = L("Filament to print internal sparse infill.");
    def->min = 1;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(1));

    def = this->add("sparse_infill_line_width", coFloatOrPercent);
    def->label = L("Sparse infill");
    def->category = L("Quality");
    def->tooltip = L("Line width of internal sparse infill. If expressed as a %, it will be computed over the nozzle diameter.");
    def->sidetext = L("mm or %");
    def->ratio_over = "nozzle_diameter";
    def->min = 0;
    def->max = 1000;
    def->max_literal = 10;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloatOrPercent(0., false));

    def = this->add("infill_wall_overlap", coPercent);
    def->label = L("Infill/Wall overlap");
    def->category = L("Strength");
    // xgettext:no-c-format, no-boost-format
    def->tooltip = L("Infill area is enlarged slightly to overlap with wall for better bonding. "
                     "The percentage value is relative to line width of sparse infill. "
                     "Set this value to ~10-15% to minimize potential over extrusion and accumulation of "
                     "material resulting in rough top surfaces.");
    def->sidetext = "%";
    def->ratio_over = "inner_wall_line_width";
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionPercent(15));
    
    def = this->add("top_bottom_infill_wall_overlap", coPercent);
    def->label = L("Top/Bottom solid infill/wall overlap");
    def->category = L("Strength");
    // xgettext:no-c-format, no-boost-format
    def->tooltip = L("Top solid infill area is enlarged slightly to overlap with wall for better bonding "
                     "and to minimize the appearance of pinholes where the top infill meets the walls. "
                     "A value of 25-30% is a good starting point, minimizing the appearance of pinholes. "
                     "The percentage value is relative to line width of sparse infill.");
    def->sidetext = "%";
    def->ratio_over = "inner_wall_line_width";
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionPercent(25));

    def = this->add("sparse_infill_speed", coFloats);
    def->label = L("Sparse infill");
    def->category = L("Speed");
    def->tooltip = L("Speed of internal sparse infill.");
    def->sidetext = "mm/s";	// milimeters per second, don't need translation
    def->min = 1;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 100. });

    def = this->add("inherits", coString);
    def->label = L("Inherits profile");
    def->tooltip = L("Name of parent profile.");
    def->full_width = true;
    def->height = 5;
    def->set_default_value(new ConfigOptionString());
    def->cli = ConfigOptionDef::nocli;

    // The following value is to be stored into the project file (AMF, 3MF, Config ...)
    // and it contains a sum of "inherits" values over the print and filament profiles.
    def = this->add("inherits_group", coStrings);
    def->set_default_value(new ConfigOptionStrings());
    def->cli = ConfigOptionDef::nocli;

    def = this->add("interface_shells", coBool);
    def->label = L("Interface shells");
    def->tooltip = L("Force the generation of solid shells between adjacent materials/volumes. "
                  "Useful for multi-extruder prints with translucent materials or manual soluble "
                  "support material.");
    def->category = L("Quality");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def           = this->add("mmu_segmented_region_max_width", coFloat);
    def->label    = L("Maximum width of a segmented region");
    def->tooltip  = L("Maximum width of a segmented region. Zero disables this feature.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min      = 0;
    def->category = L("Advanced");
    def->mode     = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.));

    def           = this->add("mmu_segmented_region_interlocking_depth", coFloat);
    def->label    = L("Interlocking depth of a segmented region");
    def->tooltip  = L("Interlocking depth of a segmented region. It will be ignored if "
                    "\"mmu_segmented_region_max_width\" is zero or if \"mmu_segmented_region_interlocking_depth\" "
                    "is bigger than \"mmu_segmented_region_max_width\". Zero disables this feature.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min      = 0;
    def->category = L("Advanced");
    def->mode     = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.));

    def           = this->add("mmu_segmented_region_extra_walls", coInt);
    def->label    = L("Extra walls on segmented regions");
    def->tooltip  = L("Adds this many extra perimeter walls to painted (multi-material) regions only, "
                    "on top of the object's normal wall count. Useful to keep a small painted mark "
                    "fully solid without thickening the whole object's walls. Zero disables this feature.");
    def->min      = 0;
    def->max      = 8;
    def->category = L("Advanced");
    def->mode     = comAdvanced;
    def->set_default_value(new ConfigOptionInt(0));

    // NEOTKO_PAINTERPRO_TAG (Idea A, s223) — painted-surface depth: force this many layers of
    // solid infill under (top) / over (bottom) a painted surface, following the painted silhouette.
    // See docs/FUTURE/SURFACE_ANCHOR_AND_CONTACT_DETECTION_RESEARCH.md §1.
    def           = this->add("mmu_segmented_region_surface_depth", coInt);
    def->label    = L("Surface depth of painted regions");
    def->tooltip  = L("Extends a painted top/bottom surface this many layers into the object as "
                    "solid infill of the painted color, following the painted silhouette. "
                    "Zero disables this feature.");
    def->min      = 0;
    def->max      = 20;
    def->category = L("Advanced");
    def->mode     = comAdvanced;
    def->set_default_value(new ConfigOptionInt(0));

    // NEOTKO_PAINTERPRO_TAG — per-color overrides for the two options above, indexed by 1-based
    // paint slot id (entry 0 unused). An entry of 0 (or a missing entry) falls back to the
    // corresponding scalar/global option. Edited from the MMU painting gizmo (Pro Mode), not
    // from the parameter tabs.
    def           = this->add("mmu_segmented_region_extra_walls_per_color", coInts);
    def->label    = L("Extra walls per painted color");
    def->tooltip  = L("Per-color override of \"Extra walls on segmented regions\", indexed by "
                    "paint color slot. 0 = use the global value.");
    def->min      = 0;
    def->max      = 8;
    def->category = L("Advanced");
    def->mode     = comAdvanced;
    def->set_default_value(new ConfigOptionInts());

    def           = this->add("mmu_segmented_region_surface_depth_per_color", coInts);
    def->label    = L("Surface depth per painted color");
    def->tooltip  = L("Per-color override of \"Surface depth of painted regions\" for painted TOP "
                    "surfaces (and for bottom ones when the bottom list is empty), indexed by "
                    "paint color slot. 0 = use the global value.");
    def->min      = 0;
    def->max      = 20;
    def->category = L("Advanced");
    def->mode     = comAdvanced;
    def->set_default_value(new ConfigOptionInts());

    // NEOTKO_PAINTERPRO_TAG 2_51 — bottom column of the per-color table. Empty list (files from
    // before 2_51) = the bottom depth follows the per-color list above, as it did then.
    def           = this->add("mmu_segmented_region_bottom_depth_per_color", coInts);
    def->label    = L("Bottom surface depth per painted color");
    def->tooltip  = L("Per-color override of \"Surface depth of painted regions\" for painted BOTTOM "
                    "surfaces, indexed by paint color slot. 0 = use the global value.");
    def->min      = 0;
    def->max      = 20;
    def->category = L("Advanced");
    def->mode     = comAdvanced;
    def->set_default_value(new ConfigOptionInts());

    // Upstream Snapmaker 2.4.2 — support / infill keys used by the ported support code.
    def = this->add("support_interface_min_area", coFloat);
    def->gui_type = ConfigOptionDef::GUIType::f_enum_open;
    def->label    = L("Minimum Support Contact Area");
    def->category = L("Support");
    def->tooltip  = L("Lower values generate more support contact surfaces.");
    def->sidetext = "mm²";	// square milimeters, don't need translation
    def->min      = 0;
    def->enum_values.push_back("0");
    def->enum_values.push_back("0.25");
    def->enum_values.push_back("0.64");
    def->enum_values.push_back("1");
    def->enum_labels.push_back("0");
    def->enum_labels.push_back("0.25");
    def->enum_labels.push_back("0.64");
    def->enum_labels.push_back("1");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.25));

    def = this->add("tree_support_transition_layers", coInt);
    def->label = L("Tree support transition layers");
    def->category = L("Support");
    def->tooltip = L("Number of transition layers between tree support interface and support body. 0 disables transition layers. Bambu Studio uses 1 layer by default; Snapmaker recommends 2 layers for better adhesion with high-shrinkage materials like ABS/PC/PA.");
    def->sidetext = L("layers");
    def->min = 0;
    def->max = 3;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(2));

    def = this->add("support_transition_perimeter", coBool);
    def->label = L("Support transition perimeter");
    def->category = L("Support");
    def->tooltip = L("Generate a perimeter loop before transition layer infill for better surface connection. Recommended to keep enabled.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(true));

    def = this->add("support_transition_speed", coFloats);
    def->label = L("Support transition speed");
    def->category = L("Speed");
    def->tooltip = L("Independent printing speed for support transition layers. Lower speed improves layer adhesion. Different from bridge_speed which is for bridging over gaps.");
    def->sidetext = L("mm/s");
    def->min = 1;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 50. });

    def = this->add("support_transition_flow_ratio", coFloatOrPercent);
    def->label = L("Support transition flow ratio");
    def->category = L("Support");
    def->tooltip = L("Flow ratio for support transition layers relative to normal support flow. Slightly lower than interface flow for a more natural transition. 0.85 = 85% of normal support flow.");
    def->sidetext = L("%");
    def->min = 0.1;
    def->max = 2.0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloatOrPercent(1.0, false));

    def = this->add("external_infill_margin", coFloatOrPercent);
    def->label = L("Anchor solid infill by X mm");
    def->category = L("Strength");
    def->tooltip  = L("This parameter grows the top/bottom/solid layers by the specified mm to anchor them into the sparse infill and support the perimeters above."
                       " Can be a %% of the width of the perimeters.");
    def->sidetext = L("mm or %");
    def->ratio_over  = "line_width";
    def->min      = 0;
    def->max_literal = 50;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloatOrPercent());

    def           = this->add("interlocking_beam", coBool);
    def->label    = L("Use beam interlocking");
    def->tooltip  = L("Generate interlocking beam structure at the locations where different filaments touch. This improves the adhesion between filaments, especially models printed in different materials.");
    def->category = L("Advanced");
    def->mode     = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def           = this->add("interlocking_beam_width", coFloat);
    def->label    = L("Interlocking beam width");
    def->tooltip  = L("The width of the interlocking structure beams.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min      = 0.01;
    def->category = L("Advanced");
    def->mode     = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.8));

    def           = this->add("interlocking_orientation", coFloat);
    def->label    = L("Interlocking direction");
    def->tooltip  = L("Orientation of interlock beams.");
    def->sidetext = "°";	// degrees, don't need translation
    def->min      = 0;
    def->max      = 360;
    def->category = L("Advanced");
    def->mode     = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(22.5));

    def           = this->add("interlocking_beam_layer_count", coInt);
    def->label    = L("Interlocking beam layers");
    def->tooltip  = L("The height of the beams of the interlocking structure, measured in number of layers. Less layers is stronger, but more prone to defects.");
    def->min      = 1;
    def->category = L("Advanced");
    def->mode     = comAdvanced;
    def->set_default_value(new ConfigOptionInt(2));

    def           = this->add("interlocking_depth", coInt);
    def->label    = L("Interlocking depth");
    def->tooltip  = L("The distance from the boundary between filaments to generate interlocking structure, measured in cells. Too few cells will result in poor adhesion.");
    def->min      = 1;
    def->category = L("Advanced");
    def->mode     = comAdvanced;
    def->set_default_value(new ConfigOptionInt(2));

    def           = this->add("interlocking_boundary_avoidance", coInt);
    def->label    = L("Interlocking boundary avoidance");
    def->tooltip  = L("The distance from the outside of a model where interlocking structures will not be generated, measured in cells.");
    def->min      = 0;
    def->category = L("Advanced");
    def->mode     = comAdvanced;
    def->set_default_value(new ConfigOptionInt(2));

    // ORCA: special flag for flow rate calibration
    def           = this->add("calib_flowrate_topinfill_special_order", coBool);
    def->mode     = comDevelop;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("ironing_type", coEnum);
    def->label = L("Ironing Type");
    def->category = L("Quality");
    def->tooltip = L("Ironing is using small flow to print on same height of surface again to make flat surface more smooth. "
                     "This setting controls which layer being ironed");
    def->enum_keys_map = &ConfigOptionEnum<IroningType>::get_enum_values();
    def->enum_values.push_back("no ironing");
    def->enum_values.push_back("top");
    def->enum_values.push_back("topmost");
    def->enum_values.push_back("solid");
    def->enum_labels.push_back(L("No ironing"));
    def->enum_labels.push_back(L("Top surfaces"));
    def->enum_labels.push_back(L("Topmost surface"));
    def->enum_labels.push_back(L("All solid layer"));
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionEnum<IroningType>(IroningType::NoIroning));

    def                = this->add("ironing_pattern", coEnum);
    def->label         = L("Ironing Pattern");
    def->tooltip       = L("The pattern that will be used when ironing.");
    def->category      = L("Quality");
    def->enum_keys_map = &ConfigOptionEnum<InfillPattern>::get_enum_values();
    def->enum_values.push_back("rectilinear");
    def->enum_values.push_back("concentric");
    def->enum_labels.push_back(L("Rectilinear"));
    def->enum_labels.push_back(L("Concentric"));
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionEnum<InfillPattern>(ipRectilinear));
    
    def = this->add("ironing_flow", coPercent);
    def->label = L("Ironing flow");
    def->category = L("Quality");
    def->tooltip = L("The amount of material to extrude during ironing. Relative to flow of normal layer height. "
                     "Too high value results in overextrusion on the surface.");
    def->sidetext = "%";
    def->ratio_over = "layer_height";
    def->min = 0;
    def->max = 100;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionPercent(10));

    def = this->add("ironing_spacing", coFloat);
    def->label = L("Ironing line spacing");
    def->category = L("Quality");
    def->tooltip = L("The distance between the lines of ironing.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min = 0;
    def->max = 1;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.1));

    def           = this->add("ironing_inset", coFloat);
    def->label    = L("Ironing inset");
    def->category = L("Quality");
    def->tooltip  = L("The distance to keep from the edges. A value of 0 sets this to half of the nozzle diameter.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min      = 0;
    def->max      = 100;
    def->mode     = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0));

    def = this->add("ironing_speed", coFloats);
    def->label = L("Ironing speed");
    def->category = L("Quality");
    def->tooltip = L("Print speed of ironing lines.");
    def->sidetext = "mm/s";	// milimeters per second, don't need translation
    def->min = 1;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 20. });

    def           = this->add("ironing_angle", coFloat);
    def->label    = L("Ironing angle");
    def->category = L("Quality");
    def->tooltip  = L("The angle ironing is done at. A negative number disables this function and uses the default method.");
    def->sidetext = "°";	// degrees, don't need translation
    def->min      = -1;
    def->max      = 359;
    def->mode     = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(-1));

    def = this->add("layer_change_gcode", coString);
    def->label = L("Layer change G-code");
    def->tooltip = L("This G-code is inserted at every layer change after the Z lift.");
    def->multiline = true;
    def->full_width = true;
    def->height = 5;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionString());

    def = this->add("time_lapse_gcode",coString);
    def->label = L("Timelapse G-code");
    def->multiline = true;
    def->full_width = true;
    def->height =5;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionString());

    def = this->add("silent_mode", coBool);
    def->label = L("Supports silent mode");
    def->tooltip = L("Whether the machine supports silent mode in which machine use lower acceleration to print.");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("emit_machine_limits_to_gcode", coBool);
    def->label = L("Emit limits to G-code");
    def->category = L("Machine limits");
    def->tooltip  = L("If enabled, the machine limits will be emitted to G-code file.\nThis option will be ignored if the G-code flavor is "
                       "set to Klipper.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(true));

    def = this->add("machine_pause_gcode", coString);
    def->label = L("Pause G-code");
    def->tooltip = L("This G-code will be used as a code for the pause print. Users can insert pause G-code in the G-code viewer.");
    def->multiline = true;
    def->full_width = true;
    def->height = 12;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionString());

    def = this->add("template_custom_gcode", coString);
    def->label = L("Custom G-code");
    def->tooltip = L("This G-code will be used as a custom code.");
    def->multiline = true;
    def->full_width = true;
    def->height = 12;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionString());

    def = this->add("small_area_infill_flow_compensation", coBool);
    def->label = L("Small area flow compensation (beta)");
    def->tooltip = L("Enable flow compensation for small infill areas.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("small_area_infill_flow_compensation_model", coStrings);
    def->label = L("Flow Compensation Model");
    def->tooltip = L(
        "Flow Compensation Model, used to adjust the flow for small infill "
        "areas. The model is expressed as a comma separated pair of values for "
        "extrusion length and flow correction factor. Each pair is on a "
        "separate line, followed by a semicolon, in the following format: \"1.234, 5.678;\"");
    def->mode = comAdvanced;
    def->gui_flags = "serialized";
    def->multiline = true;
    def->full_width = true;
    def->height = 15;
    def->set_default_value(new ConfigOptionStrings{"0,0", "\n0.2,0.4444", "\n0.4,0.6145", "\n0.6,0.7059", "\n0.8,0.7619", "\n1.5,0.8571", "\n2,0.8889", "\n3,0.9231", "\n5,0.9520", "\n10,1"});

    def = this->add("has_scarf_joint_seam", coBool);
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    {
        struct AxisDefault {
            std::string         name;
            std::vector<double> max_feedrate;
            std::vector<double> max_acceleration;
            std::vector<double> max_jerk;
        };
        std::vector<AxisDefault> axes {
            // name, max_feedrate,  max_acceleration, max_jerk
            { "x", { 500., 200. }, {  1000., 1000. }, { 10. , 10.  } },
            { "y", { 500., 200. }, {  1000., 1000. }, { 10. , 10.  } },
            { "z", {  12.,  12. }, {   500.,  200. }, {  0.2,  0.4 } },
            { "e", { 120., 120. }, {  5000., 5000. }, {  2.5,  2.5 } }
        };
        for (const AxisDefault &axis : axes) {
            std::string axis_upper = boost::to_upper_copy<std::string>(axis.name);
            // Add the machine feedrate limits for XYZE axes. (M203)
            def = this->add("machine_max_speed_" + axis.name, coFloats);
            def->full_label = (boost::format("Maximum speed %1%") % axis_upper).str();
            (void)L("Maximum speed X");
            (void)L("Maximum speed Y");
            (void)L("Maximum speed Z");
            (void)L("Maximum speed E");
            def->category = L("Machine limits");
            def->readonly = false;
            def->tooltip  = (boost::format("Maximum speed of %1% axis") % axis_upper).str();
            (void)L("Maximum X speed");
            (void)L("Maximum Y speed");
            (void)L("Maximum Z speed");
            (void)L("Maximum E speed");
            def->sidetext = "mm/s";	// milimeters per second, don't need translation
            def->min = 0;
            def->mode = comSimple;
            def->set_default_value(new ConfigOptionFloats(axis.max_feedrate));
            // Add the machine acceleration limits for XYZE axes (M201)
            def = this->add("machine_max_acceleration_" + axis.name, coFloats);
            def->full_label = (boost::format("Maximum acceleration %1%") % axis_upper).str();
            (void)L("Maximum acceleration X");
            (void)L("Maximum acceleration Y");
            (void)L("Maximum acceleration Z");
            (void)L("Maximum acceleration E");
            def->category = L("Machine limits");
            def->readonly = false;
            def->tooltip  = (boost::format("Maximum acceleration of the %1% axis") % axis_upper).str();
            (void)L("Maximum acceleration of the X axis");
            (void)L("Maximum acceleration of the Y axis");
            (void)L("Maximum acceleration of the Z axis");
            (void)L("Maximum acceleration of the E axis");
            def->sidetext = u8"mm/s²";	// milimeters per second per second, don't need translation
            def->min = 0;
            def->mode = comSimple;
            def->set_default_value(new ConfigOptionFloats(axis.max_acceleration));
            // Add the machine jerk limits for XYZE axes (M205)
            def = this->add("machine_max_jerk_" + axis.name, coFloats);
            def->full_label = (boost::format("Maximum jerk %1%") % axis_upper).str();
            (void)L("Maximum jerk X");
            (void)L("Maximum jerk Y");
            (void)L("Maximum jerk Z");
            (void)L("Maximum jerk E");
            def->category = L("Machine limits");
            def->readonly = false;
            def->tooltip  = (boost::format("Maximum jerk of the %1% axis") % axis_upper).str();
            (void)L("Maximum jerk of the X axis");
            (void)L("Maximum jerk of the Y axis");
            (void)L("Maximum jerk of the Z axis");
            (void)L("Maximum jerk of the E axis");
            def->sidetext = "mm/s";	// milimeters per second, don't need translation
            def->min = 0;
            def->mode = comSimple;
            def->set_default_value(new ConfigOptionFloats(axis.max_jerk));
        }
    }
    // M205 J... [mm] machine junction deviation limits 
    def = this->add("machine_max_junction_deviation", coFloats);
    def->full_label = L("Maximum Junction Deviation");
    def->category = L("Machine limits");
    def->tooltip = L("Maximum junction deviation (M205 J, only apply if JD > 0 for Marlin Firmware)");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats{0. ,0. });

    // M205 S... [mm/sec]
    def = this->add("machine_min_extruding_rate", coFloats);
    def->full_label = L("Minimum speed for extruding");
    def->category = L("Machine limits");
    def->tooltip = L("Minimum speed for extruding (M205 S)");
    def->sidetext = "mm/s";	// milimeters per second, don't need translation
    def->min = 0;
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionFloats{ 0., 0. });

    // M205 T... [mm/sec]
    def = this->add("machine_min_travel_rate", coFloats);
    def->full_label = L("Minimum travel speed");
    def->category = L("Machine limits");
    def->tooltip = L("Minimum travel speed (M205 T)");
    def->sidetext = "mm/s";	// milimeters per second, don't need translation
    def->min = 0;
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionFloats{ 0., 0. });

    // M204 P... [mm/sec^2]
    def = this->add("machine_max_acceleration_extruding", coFloats);
    def->full_label = L("Maximum acceleration for extruding");
    def->category = L("Machine limits");
    def->tooltip = L("Maximum acceleration for extruding (M204 P)");
    //                 "Marlin (legacy) firmware flavor will use this also "
    //                 "as travel acceleration (M204 T).");
    def->sidetext = u8"mm/s²";	// milimeters per second per second, don't need translation
    def->min = 0;
    def->readonly = false;
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionFloats{ 1500., 1250. });


    // M204 R... [mm/sec^2]
    def = this->add("machine_max_acceleration_retracting", coFloats);
    def->full_label = L("Maximum acceleration for retracting");
    def->category = L("Machine limits");
    def->tooltip = L("Maximum acceleration for retracting (M204 R)");
    def->sidetext = u8"mm/s²";	// milimeters per second per second, don't need translation
    def->min = 0;
    def->readonly = false;
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionFloats{ 1500., 1250. });

    // M204 T... [mm/sec^2]
    def = this->add("machine_max_acceleration_travel", coFloats);
    def->full_label = L("Maximum acceleration for travel");
    def->category = L("Machine limits");
    def->tooltip = L("Maximum acceleration for travel (M204 T), it only applies to Marlin 2.");
    def->sidetext = u8"mm/s²";	// milimeters per second per second, don't need translation
    def->min = 0;
    def->readonly = false;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats{ 0., 0. });

    // resonance avoidance ported over from qidi slicer
    def          = this->add("resonance_avoidance", coBool);
    def->label   = L("Resonance avoidance");
    def->tooltip = L("By reducing the speed of the outer wall to avoid the resonance zone of the printer, ringing on the surface of the "
                     "model are avoided.\n"
                     "Please turn this option off when testing ringing.");
    def->mode    = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def           = this->add("min_resonance_avoidance_speed", coFloat);
    def->label    = L("Min");
    def->tooltip  = L("Minimum speed of resonance avoidance.");
    def->sidetext = "mm/s";	// milimeters per second, don't need translation
    def->min      = 0;
    def->mode     = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(70));

    def           = this->add("max_resonance_avoidance_speed", coFloat);
    def->label    = L("Max");
    def->tooltip  = L("Maximum speed of resonance avoidance.");
    def->sidetext = "mm/s";	// milimeters per second, don't need translation
    def->min      = 0;
    def->mode     = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(120));

    def = this->add("fan_max_speed", coFloats);
    def->label = L("Fan speed");
    def->tooltip = L("Part cooling fan speed may be increased when auto cooling is enabled. "
                     "This is the maximum speed for the part cooling fan.");
    def->sidetext = "%";
    def->min = 0;
    def->max = 100;
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionFloats { 100 });

    def = this->add("max_layer_height", coFloats);
    def->label = L("Max");
    def->tooltip = L("The highest printable layer height for the extruder. "
                     "Used to limit the maximum layer height when enable adaptive layer height.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 0. });

    def = this->add("max_volumetric_extrusion_rate_slope", coFloats);
    def->label = L("Extrusion rate smoothing");
    def->tooltip = L("This parameter smooths out sudden extrusion rate changes that happen when "
                     "the printer transitions from printing a high flow (high speed/larger width) "
                     "extrusion to a lower flow (lower speed/smaller width) extrusion and vice versa.\n\n"
                     "It defines the maximum rate by which the extruded volumetric flow in mm³/s can change over time. "
                     "Higher values mean higher extrusion rate changes are allowed, resulting in faster speed transitions.\n\n"
                     "A value of 0 disables the feature.\n\n"
                     "For a high speed, high flow direct drive printer (like the Bambu lab or Voron) this value is usually not needed. "
                     "However it can provide some marginal benefit in certain cases where feature speeds vary greatly. For example, "
                     "when there are aggressive slowdowns due to overhangs. In these cases a high value of around 300-350 mm³/s² is "
                     "recommended as this allows for just enough smoothing to assist pressure advance achieve a smoother flow transition.\n\n"
                     "For slower printers without pressure advance, the value should be set much lower. "
                     "A value of 10-15 mm³/s² is a good starting point for direct drive extruders and 5-10 mm³/s² for Bowden style.\n\n"
                     "This feature is known as Pressure Equalizer in Prusa slicer.\n\n"
                     "Note: this parameter disables arc fitting.");
    def->sidetext = u8"mm³/s²";	// cubic milimeters per second per second, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 0. });

    def = this->add("max_volumetric_extrusion_rate_slope_segment_length", coFloats);
    def->label = L("Smoothing segment length");
    def->tooltip = L("A lower value results in smoother extrusion rate transitions. "
                     "However, this results in a significantly larger G-code file and more instructions for the printer to process.\n\n"
                     "Default value of 3 works well for most cases. If your printer is stuttering, increase this value to reduce the number of adjustments made.\n\n"
                     "Allowed values: 0.5-5");
    def->min = 0.5;
    def->max = 5;
    def->sidetext = "mm";	// milimeters, don't need translation
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 3. });

    def = this->add("extrusion_rate_smoothing_external_perimeter_only", coBools);
    def->label = L("Apply only on external features");
    def->tooltip = L("Applies extrusion rate smoothing only on external perimeters and overhangs. This can help reduce artefacts due to sharp speed transitions on externally visible "
                     "overhangs without impacting the print speed of features that will not be visible to the user.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBools{ false });


    def = this->add("fan_min_speed", coFloats);
    def->label = L("Fan speed");
    def->tooltip = L("Minimum speed for part cooling fan.");
    def->sidetext = "%";
    def->min = 0;
    def->max = 100;
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionFloats { 20 });

    def = this->add("additional_cooling_fan_speed", coInts);
    def->label = L("Fan speed");
    def->tooltip = L("Speed of auxiliary part cooling fan. Auxiliary fan will run at this speed during printing except the first several layers "
                     "which is defined by no cooling layers.\nPlease enable auxiliary_fan in printer settings to use this feature. G-code command: M106 P2 S(0-255)");
    def->sidetext = "%";
    def->min = 0;
    def->max = 100;
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionInts { 0 });

    def = this->add("min_layer_height", coFloats);
    def->label = L("Min");
    def->tooltip = L("The lowest printable layer height for the extruder. "
                     "Used to limit the minimum layer height when enable adaptive layer height.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 0.07 });

    def = this->add("slow_down_min_speed", coFloats);
    def->label = L("Min print speed");
    def->tooltip = L("The minimum print speed to which the printer slows down to maintain the minimum layer time defined above "
                     "when the slowdown for better layer cooling is enabled.");
    def->sidetext = "mm/s";	// milimeters per second, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 10. });

    def = this->add("nozzle_diameter", coFloats);
    def->label = L("Nozzle diameter");
    def->tooltip = L("The diameter of nozzle.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->mode = comAdvanced;
    def->max = 100;
    def->set_default_value(new ConfigOptionFloats { 0.4 });

    def = this->add("notes", coString);
    def->label = L("Configuration notes");
    def->tooltip = L("You can put here your personal notes. This text will be added to the G-code "
                   "header comments.");
    def->multiline = true;
    def->full_width = true;
    def->height = 13;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionString());

    def = this->add("host_type", coEnum);
    def->label = L("Host Type");
    def->tooltip = L("Snapmaker Orca can upload G-code files to a printer host. This field must contain "
                   "the kind of the host.");
    def->enum_keys_map = &ConfigOptionEnum<PrintHostType>::get_enum_values();
    def->enum_values.push_back("prusalink");
    def->enum_values.push_back("prusaconnect");
    def->enum_values.push_back("octoprint");
    def->enum_values.push_back("duet");
    def->enum_values.push_back("flashair");
    def->enum_values.push_back("astrobox");
    def->enum_values.push_back("repetier");
    def->enum_values.push_back("mks");
    def->enum_values.push_back("esp3d");
    def->enum_values.push_back("crealityprint");
    def->enum_values.push_back("obico");
    def->enum_values.push_back("flashforge");
    def->enum_values.push_back("simplyprint");
    def->enum_values.push_back("elegoolink");
    def->enum_labels.push_back("PrusaLink");
    def->enum_labels.push_back("PrusaConnect");
    def->enum_labels.push_back("Octo/Klipper");
    def->enum_labels.push_back("Duet");
    def->enum_labels.push_back("FlashAir");
    def->enum_labels.push_back("AstroBox");
    def->enum_labels.push_back("Repetier");
    def->enum_labels.push_back("MKS");
    def->enum_labels.push_back("ESP3D");
    def->enum_labels.push_back("CrealityPrint");
    def->enum_labels.push_back("Obico");
    def->enum_labels.push_back("Flashforge");
    def->enum_labels.push_back("SimplyPrint");
    def->enum_labels.push_back("Elegoo Link");
    def->mode = comAdvanced;
    def->cli = ConfigOptionDef::nocli;
    def->set_default_value(new ConfigOptionEnum<PrintHostType>(htOctoPrint));
    

    def = this->add("nozzle_volume", coFloat);
    def->label = L("Nozzle volume");
    def->tooltip = L("Volume of nozzle between the cutter and the end of nozzle.");
    def->sidetext = u8"mm³";	// cubic milimeters, don't need translation
    def->mode = comAdvanced;
    def->readonly = false;
    def->set_default_value(new ConfigOptionFloat { 0.0 });

    // Snapmaker: flow-variant support -------------------------------------------------------------
    // TODO：Revise the copy and add translations
    def = this->add("filament_volume_type", coEnums);
    def->label = L("Filament volume type");
    def->tooltip = L("Flow type of each filament (one entry per filament, e.g. standard / high_flow). "
                     "The GUI writes its filament-to-flow-type mapping here; flow-variant array options "
                     "are read at the index the filament's flow type resolves to in the corresponding "
                     "*_flow_support list.");
    def->enum_keys_map = &ConfigOptionEnum<FilamentVolumeType>::get_enum_values();
    def->enum_values.push_back(FLOW_MODE_STANDARD);
    def->enum_values.push_back(FLOW_MODE_HIGH_FLOW);
    def->enum_labels.push_back(L("Standard"));
    def->enum_labels.push_back(L("High flow"));
    def->mode = comDevelop;
    def->cli = ConfigOptionDef::nocli;
    def->set_default_value(new ConfigOptionEnumsGeneric { fvtStandard });

    // One entry per extruder (listed in extruder_option_keys(), so it is resized together with
    // nozzle_diameter by set_num_extruders()). Shares the standard/high_flow value domain of
    // FilamentVolumeType; unrelated to the device-side NozzleVolumeType (nvtNormal/nvtBigTraffic).
    def = this->add("nozzle_volume_type", coEnums);
    def->label = L("Nozzle volume type");
    def->tooltip = L("Flow type of the nozzle installed on each extruder "
                     "(one entry per extruder, e.g. standard / high_flow).");
    def->enum_keys_map = &ConfigOptionEnum<FilamentVolumeType>::get_enum_values();
    def->enum_values.push_back(FLOW_MODE_STANDARD);
    def->enum_values.push_back(FLOW_MODE_HIGH_FLOW);
    def->enum_labels.push_back(L("Standard"));
    def->enum_labels.push_back(L("High flow"));
    def->mode = comDevelop;
    def->cli = ConfigOptionDef::nocli;
    def->set_default_value(new ConfigOptionEnumsGeneric { fvtStandard });

    const ProjectSchemaDefinition& project_schema = ProjectSchemaRegistry::definition();
    def = this->add(project_schema.config_key, coInt);
    def->label = L("Project schema version");
    def->tooltip = L("Version of the project configuration schema stored in the 3MF project.");
    def->min = 1;
    def->mode = comDevelop;
    def->cli = ConfigOptionDef::nocli;
    def->set_default_value(new ConfigOptionInt(project_schema.current_version));

    def = this->add("filament_flow_support", coStrings);
    def->label = L("Filament flow support");
    def->tooltip = L("Flow variants this filament preset provides values for. Multi-valued filament "
                     "options are ordered accordingly, the first value belongs to the standard mode.");
    def->mode = comDevelop;
    def->cli = ConfigOptionDef::nocli;
    def->set_default_value(new ConfigOptionStrings { FLOW_MODE_STANDARD });

    def = this->add("process_flow_support", coStrings);
    def->label = L("Process flow support");
    def->tooltip = L("Flow variants this process preset provides values for. Multi-valued process "
                     "options are ordered accordingly, the first value belongs to the standard mode.");
    def->mode = comDevelop;
    def->cli = ConfigOptionDef::nocli;
    def->set_default_value(new ConfigOptionStrings { FLOW_MODE_STANDARD });

    def = this->add("printer_flow_support", coStrings);
    def->label = L("Printer flow support");
    def->tooltip = L("Flow variants this printer preset provides values for. Multi-valued printer "
                     "options are ordered accordingly, the first value belongs to the standard mode.");
    def->mode = comDevelop;
    def->cli = ConfigOptionDef::nocli;
    def->set_default_value(new ConfigOptionStrings { FLOW_MODE_STANDARD });

    def = this->add("filament_grouping_mode", coString);
    def->label = L("Filament grouping mode");
    def->tooltip = L("Slicing mode chosen from the slice-button hover popup: standard keeps every "
                     "filament on standard flow; custom uses the mapping from the custom filament "
                     "grouping dialog.");
    def->mode = comDevelop;
    def->cli = ConfigOptionDef::nocli;
    def->set_default_value(new ConfigOptionString(FILAMENT_GROUPING_STANDARD));

    def = this->add("filament_flow_step_size", coInts);
    def->label = L("Filament flow step size");
    def->tooltip = L("Segment length (number of declared flow variants) of each filament inside the "
                     "interleaved filament arrays of a composed config. Filament i owns the segment "
                     "starting at the sum of the preceding step sizes. Generated when the full config "
                     "is composed, not part of any preset.");
    def->mode = comDevelop;
    def->cli = ConfigOptionDef::nocli;
    def->set_default_value(new ConfigOptionInts { 1 });
    // end Snapmaker: flow-variant support -------------------------------------------------------------

    def = this->add("cooling_tube_retraction", coFloat);
    def->label = L("Cooling tube position");
    def->tooltip = L("Distance of the center-point of the cooling tube from the extruder tip.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(91.5));

    def = this->add("cooling_tube_length", coFloat);
    def->label = L("Cooling tube length");
    def->tooltip = L("Length of the cooling tube to limit space for cooling moves inside it.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(5.));

    def = this->add("high_current_on_filament_swap", coBool);
    def->label = L("High extruder current on filament swap");
    def->tooltip = L("It may be beneficial to increase the extruder motor current during the filament exchange"
                   " sequence to allow for rapid ramming feed rates and to overcome resistance when loading"
                   " a filament with an ugly shaped tip.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(0));

    def = this->add("parking_pos_retraction", coFloat);
    def->label = L("Filament parking position");
    def->tooltip = L("Distance of the extruder tip from the position where the filament is parked "
                      "when unloaded. This should match the value in printer firmware.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(92.));

    def = this->add("extra_loading_move", coFloat);
    def->label = L("Extra loading distance");
    def->tooltip = L("When set to zero, the distance the filament is moved from parking position during load "
                      "is exactly the same as it was moved back during unload. When positive, it is loaded further, "
                      "if negative, the loading move is shorter than unloading.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(-2.));

    def = this->add("start_end_points", coPoints);
    def->label = L("Start end points");
    def->tooltip  = L("The start and end points which is from cutter area to garbage can.");
    def->mode     = comDevelop;
    def->readonly = true;
    // start and end point is from the change_filament_gcode
    def->set_default_value(new ConfigOptionPoints{Vec2d(30, -3), Vec2d(54, 245)});

    def = this->add("reduce_infill_retraction", coBool);
    def->label = L("Reduce infill retraction");
    def->tooltip = L("Don't retract when the travel is in infill area absolutely. That means the oozing can't been seen. "
                     "This can reduce times of retraction for complex model and save printing time, but make slicing and "
                     "G-code generating slower.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("ooze_prevention", coBool);
    def->label = L("Enable");
    def->tooltip = L("This option will drop the temperature of the inactive extruders to prevent oozing.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("filename_format", coString);
    def->label = L("Filename format");
    def->tooltip = L("Users can define the project file name when exporting.");
    def->full_width = true;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionString("{input_filename_base}_{filament_type[initial_tool]}_{print_time}.gcode"));

    def = this->add("make_overhang_printable", coBool);
    def->label = L("Make overhangs printable");
    def->category = L("Quality");
    def->tooltip = L("Modify the geometry to print overhangs without support material.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("make_overhang_printable_angle", coFloat);
    def->label = L("Make overhangs printable - Maximum angle");
    def->category = L("Quality");
    def->tooltip = L("Maximum angle of overhangs to allow after making more steep overhangs printable."
                     "90° will not change the model at all and allow any overhang, while 0 will "
                     "replace all overhangs with conical material.");
    def->sidetext = "°";	// degrees, don't need translation
    def->mode = comAdvanced;
    def->min = 0.;
    def->max = 90.;
    def->set_default_value(new ConfigOptionFloat(55.));

    def = this->add("make_overhang_printable_hole_size", coFloat);
    def->label = L("Make overhangs printable - Hole area");
    def->category = L("Quality");
    def->tooltip = L("Maximum area of a hole in the base of the model before it's filled by conical material. "
                     "A value of 0 will fill all the holes in the model base.");
    def->sidetext = "mm²";	// square milimeters, don't need translation
    def->mode = comAdvanced;
    def->min = 0.;
    def->set_default_value(new ConfigOptionFloat(0.));

    def = this->add("detect_overhang_wall", coBool);
    def->label = L("Detect overhang wall");
    def->category = L("Quality");
    def->tooltip = L("Detect the overhang percentage relative to line width and use different speed to print. "
                     "For 100%% overhang, bridge speed is used.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(true));

    def = this->add("wall_filament", coInt);
    def->gui_type = ConfigOptionDef::GUIType::i_enum_open;
    def->label = L("Walls");
    def->category = L("Extruders");
    def->tooltip = L("Filament to print walls.");
    def->min = 1;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(1));

    def = this->add("inner_wall_line_width", coFloatOrPercent);
    def->label = L("Inner wall");
    def->category = L("Quality");
    def->tooltip = L("Line width of inner wall. If expressed as a %, it will be computed over the nozzle diameter.");
    def->sidetext = L("mm or %");
    def->ratio_over = "nozzle_diameter";
    def->min = 0;
    def->max = 1000;
    def->max_literal = 10;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloatOrPercent(0., false));

    def = this->add("inner_wall_speed", coFloats);
    def->label = L("Inner wall");
    def->category = L("Speed");
    def->tooltip = L("Speed of inner wall.");
    def->sidetext = "mm/s";	// milimeters per second, don't need translation
    def->aliases = { "perimeter_feed_rate" };
    def->min = 1;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 60. });

    def = this->add("wall_loops", coInt);
    def->label = L("Wall loops");
    def->category = L("Strength");
    def->tooltip = L("Number of walls of every layer.");
    def->min = 0;
    def->max = 1000;
    def->set_default_value(new ConfigOptionInt(2));
    
    // NEOTKO_FACEWALLS_TAG 22-dic — docs/WIP/ZONAS_MUROS/ZONAS_MUROS.md
    def = this->add("inner_face_wall_loops", coInt);
    def->label = L("Walls on inner faces");
    def->category = L("Strength");
    def->tooltip = L("Number of walls on the inside faces: the inside of a\n"
                     "hollow vase or tube, and every other hole (screw holes\n"
                     "too). The outside keeps 'Wall loops'.\n"
                     "0 = same as 'Wall loops'.\n"
                     "The walls are decided before the infill, so there are no\n"
                     "walls in between and the infill is one single area.\n"
                     "Where the wall is too thin for all of them, the extra\n"
                     "walls stop next to the ones of the other face.\n"
                     "A cup sliced without infill as one solid has no inside\n"
                     "face, and an opening through the side joins inside and\n"
                     "outside: both count as outside there. Classic only.");
    def->min = 0;
    def->max = 1000;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(0));

    def = this->add("alternate_extra_wall", coBool);
    def->label = L("Alternate extra wall");
    def->category = L("Strength");
    def->tooltip = L("This setting adds an extra wall to every other layer. This way the infill gets wedged vertically between the walls, resulting in stronger prints.\n\n"
                     "When this option is enabled, the ensure vertical shell thickness option needs to be disabled.\n\n"
                     "Using lightning infill together with this option is not recommended as there is limited infill to anchor the extra perimeters to.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));
    
    def = this->add("post_process", coStrings);
    def->label = L("Post-processing Scripts");
    def->tooltip = L("If you want to process the output G-code through custom scripts, "
                   "just list their absolute paths here. Separate multiple scripts with a semicolon. "
                   "Scripts will be passed the absolute path to the G-code file as the first argument, "
                   "and they can access the Snapmaker Orca config settings by reading environment variables.");
    def->gui_flags = "serialized";
    def->multiline = true;
    def->full_width = true;
    def->height = 6;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionStrings());

    // NEOTKO_GCODE_REPROCESSOR — internal, never shown in a Tab (comDevelop + not registered
    // in any OptionsGroup). Holds the JSON rule list edited from the Expert G-code Reprocessor
    // panel in Preview; consumed post-slice, before the final G-code copy.
    def = this->add("expert_gcode_reprocessor_rules", coString);
    def->label = L("Expert G-code Reprocessor Rules (internal)");
    def->tooltip = L("Internal JSON blob storing G-code Reprocessor rules. Not meant to be edited directly.");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionString(""));

    def = this->add("mixed_color_layer_height_a", coFloat);
    def->label = L("Dithering cadence height A");
    def->category = L("Others");
    def->tooltip = L("Layer height contribution of component A for dithering virtual filaments. "
                     "Set to 0 to use normal 1-layer A / 1-layer B alternation.\n\n"
                     "Detailed mixed filament setting explanations will be published once the project wiki is available.");
    def->sidetext = "mm";
    def->min = 0.;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.0));

    def = this->add("mixed_color_layer_height_b", coFloat);
    def->label = L("Dithering cadence height B");
    def->category = L("Others");
    def->tooltip = L("Layer height contribution of component B for dithering virtual filaments. "
                     "Set to 0 to use normal 1-layer A / 1-layer B alternation.\n\n"
                     "Detailed mixed filament setting explanations will be published once the project wiki is available.");
    def->sidetext = "mm";
    def->min = 0.;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.0));

    def = this->add("mixed_filament_gradient_mode", coBool);
    def->label = L("Height-weighted cadence");
    def->category = L("Others");
    def->tooltip = L("Enable height-weighted cadence for mixed filaments. "
                     "Limitation: only one height-weighted mixed color should be present at a given Z plane, "
                     "because independent per-color layer heights are not supported and the resulting layer height applies to the whole plane. "
                     "When disabled, layer-cycle cadence is used.\n\n"
                     "Detailed mixed filament setting explanations will be published once the project wiki is available.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("mixed_filament_height_lower_bound", coFloat);
    def->label = L("Local-Z lower height bound");
    def->category = L("Others");
    def->tooltip = L("Lower bound used when Local-Z mixed-filament dithering chooses per-color sublayer heights.\n\n"
                     "Smaller values let Local-Z use thinner sublayers for a color when needed.\n\n"
                     "Detailed mixed filament setting explanations will be published once the project wiki is available.");
    def->sidetext = "mm";
    def->min = 0.01;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.04));

    def = this->add("mixed_filament_height_upper_bound", coFloat);
    def->label = L("Local-Z upper height bound");
    def->category = L("Others");
    def->tooltip = L("Upper bound used when Local-Z mixed-filament dithering chooses per-color sublayer heights.\n\n"
                     "Larger values let Local-Z use thicker sublayers for a color when needed.\n\n"
                     "Detailed mixed filament setting explanations will be published once the project wiki is available.");
    def->sidetext = "mm";
    def->min = 0.01;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.16));

    def = this->add("mixed_filament_advanced_dithering", coBool);
    def->label = L("Advanced dithering");
    def->category = L("Others");
    def->tooltip = L("Distribute mixed filament layer-cycle cadence using an advanced ordered dithering pattern "
                     "instead of a simple contiguous A-then-B run. This can reduce visible striping for some hues.\n\n"
                     "This is an even more experimental mode and the perceived color may differ from normal dithering "
                     "for the same filament pair and ratio.\n\n"
                     "Detailed mixed filament setting explanations will be published once the project wiki is available.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("mixed_filament_pointillism_pixel_size", coFloat);
    def->label = L("Pointillisme pixel size");
    def->category = L("Others");
    def->tooltip = L("Length of one pointillisme segment along an extrusion path for same-layer pointillisme mode. "
                     "Set to 0 to use automatic nozzle-based sizing.\n\n"
                     "Warning: Same-layer pointillisme is extremely experimental and may produce unusable results.");
    def->sidetext = "mm";
    def->min = 0.;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.0));

    def = this->add("mixed_filament_pointillism_line_gap", coFloat);
    def->label = L("Pointillisme line gap");
    def->category = L("Others");
    def->tooltip = L("Optional non-extruded spacing between adjacent pointillisme segments. "
                     "Increase carefully to improve separation and print quality.\n\n"
                     "Warning: Same-layer pointillisme is extremely experimental and may produce unusable results.");
    def->sidetext = "mm";
    def->min = 0.;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.0));

    def = this->add("mixed_filament_component_bias_enabled", coBool);
    def->label = L("Enable mixed filament bias");
    def->category = L("Others");
    def->tooltip = L("Show and apply the per-row mixed filament Bias control.\n\n"
                     "When enabled, the selected filament in a mixed pair is recessed slightly so the other component becomes more visible.\n\n"
                     "Bias is ignored for grouped wall patterns, same-layer pointillisme, and Local Z dithering.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("mixed_filament_surface_indentation", coFloat);
    def->label = L("Selective Expansion contraction");
    def->category = L("Others");
    def->tooltip = L("XY offset applied to mixed-filament painted regions before region assignment.\n\n"
                     "Positive values contract the mixed zone inward. Negative values expand it outward.\n\n"
                     "This applies to mixed filament usage in layer cadence, height cadence, same-layer pointillisme, and local Z dithering.");
    def->sidetext = "mm";
    def->min = -2.0;
    def->max = 2.0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.0));

    def = this->add("mixed_filament_region_collapse", coBool);
    def->label = L("Collapse same-color mixed regions");
    def->category = L("Others");
    def->tooltip = L("Merge ordinary mixed-filament painted regions into a single area when they resolve to the same physical filament on a layer.\n\n"
                     "This improves continuity for adjacent same-color areas.\n\n"
                     "Subdivide Mix Layer disables this behavior, and gradient mixed regions also bypass it because they use the Local-Z pipeline.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(true));

    def = this->add("mixed_filament_definitions", coString);
    def->label = L("Mixed filament custom definitions");
    def->tooltip = L("Serialized custom mixed filament rows.\n\n"
                     "Detailed mixed filament setting explanations will be published once the project wiki is available.");
    def->gui_flags = "serialized";
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionString(""));

    def = this->add("dithering_z_step_size", coFloat);
    def->label = L("Dithering Z step size");
    def->category = L("Others");
    def->tooltip = L("Layer height used in Z zones painted with dithering (mixed virtual filaments). "
                     "Set to 0 to keep normal layer height in those zones.\n\n"
                     "Detailed mixed filament setting explanations will be published once the project wiki is available.");
    def->sidetext = "mm";
    def->min = 0.;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.0));

    def = this->add("dithering_local_z_mode", coBool);
    def->label = L("Subdivide Mix Layer");
    def->category = L("Material");
    def->tooltip  = L("Enable \"Subdivide Mix Layer\" for mixing areas. Layer height will be subdivided for better color mixing results.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("dithering_local_z_whole_objects", coBool);
    def->label = L("Full domain");
    def->category = L("Others");
    def->tooltip = L("Experimental. Apply Local-Z thinning across whole mixed-color regions instead of limiting the effect strictly to painted mixed masks.\n\n"
                     "Only available when Subdivide Mix Layer is enabled.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("dithering_local_z_infill", coBool);
    def->label = L("Apply subdivision to infill");
    def->category = L("Material");
    def->tooltip = L("Experimental. When Subdivide Mix Layer is enabled, also apply the same subdivision to infill inside mixed-color areas.\n\n"
                     "This is enabled automatically with Subdivide Mix Layer. Turn it off to keep infill on the normal layer height.\n\n"
                     "It can improve internal color mixing, but may add toolchanges and affect infill behavior.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("dithering_local_z_direct_multicolor", coBool);
    def->label = L("Use direct multicolor Local-Z solver");
    def->category = L("Others");
    def->tooltip = L("Experimental. For mixed rows with 3 or more physical filaments, allocate Local-Z sublayers directly across all components with carry-over error between layers instead of collapsing them into pair cadence.\n\n"
                     "This can reduce visible banding in multicolor Local-Z blends at the cost of more toolchanges. It is ignored when explicit Local-Z A/B heights are set.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(true));

    def = this->add("dithering_step_painted_zones_only", coBool);
    def->label = L("Use step size in painted zones only");
    def->category = L("Others");
    def->tooltip = L("When enabled, dithering Z step size is applied only where mixed filament is painted. "
                     "Unpainted zones keep their original layer height.\n\n"
                     "Detailed mixed filament setting explanations will be published once the project wiki is available.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(true));
    
    def = this->add("printer_model", coString);
    def->label = L("Printer type");
    def->tooltip = L("Type of the printer.");
    def->set_default_value(new ConfigOptionString());
    def->cli = ConfigOptionDef::nocli;

    def = this->add("printer_notes", coString);
    def->label = L("Printer notes");
    def->tooltip = L("You can put your notes regarding the printer here.");
    def->multiline = true;
    def->full_width = true;
    def->height = 13;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionString());
    
    def = this->add("printer_variant", coString);
    def->label = L("Printer variant");
    //def->tooltip = L("Name of the printer variant. For example, the printer variants may be differentiated by a nozzle diameter.");
    def->set_default_value(new ConfigOptionString());
    def->cli = ConfigOptionDef::nocli;

    def = this->add("print_settings_id", coString);
    def->set_default_value(new ConfigOptionString());
    //BBS: open this option to command line
    //def->cli = ConfigOptionDef::nocli;

    def = this->add("printer_settings_id", coString);
    def->set_default_value(new ConfigOptionString());
    //BBS: open this option to command line
    //def->cli = ConfigOptionDef::nocli;

    def = this->add("raft_contact_distance", coFloat);
    def->label = L("Raft contact Z distance");
    def->category = L("Support");
    def->tooltip = L("Z gap between object and raft. Ignored for soluble interface.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.1));

    def = this->add("raft_expansion", coFloat);
    def->label = L("Raft expansion");
    def->category = L("Support");
    def->tooltip = L("Expand all raft layers in XY plane.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(1.5));

    def = this->add("raft_first_layer_density", coPercent);
    def->label = L("Initial layer density");
    def->category = L("Support");
    def->tooltip = L("Density of the first raft or support layer.");
    def->sidetext = "%";
    def->min = 10;
    def->max = 100;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionPercent(90));

    def = this->add("raft_first_layer_expansion", coFloat);
    def->label = L("Initial layer expansion");
    def->category = L("Support");
    def->tooltip = L("Expand the first raft or support layer to improve bed plate adhesion, -1 means auto");
    def->sidetext = "mm";	// milimeters, don't need translation
    // Upstream Snapmaker 2.4.2: -1 = auto (SupportCommon.cpp / TreeSupport.cpp already port it). The
    // 2.4.2 profiles ship -1, so min 0 made every U1 3MF report «Invalid values found in the 3mf».
    def->min = -1;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(-1));

    def = this->add("raft_layers", coInt);
    def->label = L("Raft layers");
    def->category = L("Support");
    def->tooltip = L("Object will be raised by this number of support layers. "
                     "Use this function to avoid warping when printing ABS.");
    def->sidetext = L("layers");
    def->min = 0;
    def->max = 100;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(0));

    def = this->add("resolution", coFloat);
    def->label = L("Resolution");
    def->tooltip = L("The G-code path is generated after simplifying the contour of models to avoid too many points and G-code lines. "
                     "Smaller value means higher resolution and more time to slice.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.01));

    def = this->add("retraction_minimum_travel", coFloats);
    def->label = L("Travel distance threshold");
    def->tooltip = L("Only trigger retraction when the travel distance is longer than this threshold.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 2. });

    def = this->add("retract_before_wipe", coPercents);
    def->label = L("Retract amount before wipe");
    def->tooltip = L("The length of fast retraction before wipe, relative to retraction length.");
    def->sidetext = "%";
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionPercents { 100 });

    def = this->add("retract_when_changing_layer", coBools);
    def->label = L("Retract when change layer");
    def->tooltip = L("Force a retraction when changes layer.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBools { false });

    def = this->add("retraction_length", coFloats);
    def->label = L("Length");
    def->full_label = L("Retraction Length");
    def->tooltip = L("Some amount of material in extruder is pulled back to avoid ooze during long travel. "
                     "Set zero to disable retraction.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionFloats { 0.8 });

    def = this->add("enable_long_retraction_when_cut",coInt);
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionInt {0});

    def = this->add("long_retractions_when_cut", coBools);
    def->label = L("Long retraction when cut (beta)");
    def->tooltip = L("Experimental feature: Retracting and cutting off the filament at a longer distance during changes to minimize purge. "
                     "While this reduces flush significantly, it may also raise the risk of nozzle clogs or other printing problems.");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionBools {false});

    def = this->add("retraction_distances_when_cut",coFloats);
    def->label = L("Retraction distance when cut");
    def->tooltip = L("Experimental feature: Retraction length before cutting off during filament change.");
    def->mode = comDevelop;
    def->min = 10;
    def->max = 18;
    def->set_default_value(new ConfigOptionFloats {18});

    def = this->add("retract_length_toolchange", coFloats);
    def->label = L("Retraction Length (Toolchange)");
    //def->full_label = L("Retraction Length (Toolchange)");
    def->full_label = "Retraction Length (Toolchange)";
    //def->tooltip = L("When retraction is triggered before changing tool, filament is pulled back "
    //               "by the specified amount (the length is measured on raw filament, before it enters "
    //               "the extruder).");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 10. });

    def = this->add("z_hop", coFloats);
    def->label = L("Z-hop height");
    def->tooltip = L("Whenever the retraction is done, the nozzle is lifted a little to create clearance between nozzle and the print. "
                     "It prevents nozzle from hitting the print when travel move. "
                     "Using spiral lines to lift Z can prevent stringing.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->mode = comSimple;
    def->min = 0;
    def->max = 5;
    def->set_default_value(new ConfigOptionFloats { 0.4 });

    def             = this->add("retract_lift_above", coFloats);
    def->label      = L("Z-hop lower boundary");
    def->tooltip    = L("Z-hop will only come into effect when Z is above this value and is below the parameter: \"Z-hop upper boundary\".");
    def->sidetext   = "mm";	// milimeters, don't need translation
    def->mode       = comAdvanced;
    def->min        = 0;
    def->set_default_value(new ConfigOptionFloats{0.});

    def             = this->add("retract_lift_below", coFloats);
    def->label      = L("Z-hop upper boundary");
    def->tooltip    = L("If this value is positive, Z-hop will only come into effect when Z is above the parameter: \"Z-hop lower boundary\" and is below this value.");
    def->sidetext   = "mm";	// milimeters, don't need translation
    def->mode       = comAdvanced;
    def->min        = 0;
    def->set_default_value(new ConfigOptionFloats{0.});

    def = this->add("z_hop_types", coEnums);
    def->label = L("Z-hop type");
    def->tooltip = L("Type of Z-hop.");
    def->enum_keys_map = &ConfigOptionEnum<ZHopType>::get_enum_values();
    def->enum_values.push_back("Auto Lift");
    def->enum_values.push_back("Normal Lift");
    def->enum_values.push_back("Slope Lift");
    def->enum_values.push_back("Spiral Lift");
    def->enum_labels.push_back(L("Auto"));
    def->enum_labels.push_back(L("Normal"));
    def->enum_labels.push_back(L("Slope"));
    def->enum_labels.push_back(L("Spiral"));
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionEnumsGeneric{ ZHopType::zhtSlope });

    def = this->add("z_hop_when_prime", coBools);
    def->label = L("Z hop when moving to tower");
    def->mode  = comAdvanced;
    def->set_default_value(new ConfigOptionBools{true});

    def = this->add("travel_slope", coFloats);
    def->label = L("Traveling angle");
    def->tooltip = L("Traveling angle for Slope and Spiral Z-hop type. Setting it to 90° results in Normal Lift.");
    def->sidetext = "°";	// degrees, don't need translation
    def->mode = comAdvanced;
    def->min = 1;
    def->max = 90;
    def->set_default_value(new ConfigOptionFloats { 3 });

    def = this->add("retract_lift_above", coFloats);
    def->label = L("Only lift Z above");
    def->tooltip = L("If you set this to a positive value, Z lift will only take place above the specified absolute Z.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats{0.});

    def = this->add("retract_lift_below", coFloats);
    def->label = L("Only lift Z below");
    def->tooltip = L("If you set this to a positive value, Z lift will only take place below the specified absolute Z.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats{0.});

    def = this->add("retract_lift_enforce", coEnums);
    def->label = L("On surfaces");
    def->tooltip = L("Enforce Z-Hop behavior. This setting is impacted by the above settings (Only lift Z above/below).");
    def->enum_keys_map = &ConfigOptionEnum<RetractLiftEnforceType>::get_enum_values();
    def->enum_values.push_back("All Surfaces");
    def->enum_values.push_back("Top Only");
    def->enum_values.push_back("Bottom Only");
    def->enum_values.push_back("Top and Bottom");
    def->enum_labels.push_back(L("All Surfaces"));
    def->enum_labels.push_back(L("Top Only"));
    def->enum_labels.push_back(L("Bottom Only"));
    def->enum_labels.push_back(L("Top and Bottom"));
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionEnumsGeneric{RetractLiftEnforceType ::rletAllSurfaces});

    def = this->add("retract_restart_extra", coFloats);
    def->label = L("Extra length on restart");
    def->tooltip = L("When the retraction is compensated after the travel move, the extruder will push "
                  "this additional amount of filament. This setting is rarely needed.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 0. });

    def = this->add("retract_restart_extra_toolchange", coFloats);
    def->label = L("Extra length on restart");
    def->tooltip = L("When the retraction is compensated after changing tool, the extruder will push "
                  "this additional amount of filament.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 0. });

    def = this->add("retraction_speed", coFloats);
    def->label = L("Retraction Speed");
    def->full_label = L("Retraction Speed");
    def->tooltip = L("Speed for retracting filament from the nozzle.");
    def->sidetext = "mm/s";	// milimeters per second, don't need translation
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 30. });

    def = this->add("deretraction_speed", coFloats);
    def->label = L("De-retraction Speed");
    def->full_label = L("De-retraction Speed");
    def->tooltip = L("Speed for reloading filament into the nozzle. Zero means same speed of retraction.");
    def->sidetext = "mm/s";	// milimeters per second, don't need translation
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 0. });

    def = this->add("use_firmware_retraction", coBool);
    def->label = L("Use firmware retraction");
    def->tooltip = L("This experimental setting uses G10 and G11 commands to have the firmware "
                   "handle the retraction. This is only supported in recent Marlin.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("bbl_calib_mark_logo", coBool);
    def->label = L("Show auto-calibration marks");
    //def->tooltip = L("");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(true));

    def = this->add("disable_m73", coBool);
    def->label = L("Disable set remaining print time");
    def->tooltip = L("Disable generating of the M73: Set remaining print time in the final G-code.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("seam_position", coEnum);
    def->label = L("Seam position");
    def->category = L("Quality");
    def->tooltip = L("The start position to print each part of outer wall.");
    def->enum_keys_map = &ConfigOptionEnum<SeamPosition>::get_enum_values();
    def->enum_values.push_back("nearest");
    def->enum_values.push_back("aligned");
    def->enum_values.push_back("aligned_back");
    def->enum_values.push_back("back");
    def->enum_values.push_back("random");
    def->enum_labels.push_back(L("Nearest"));
    def->enum_labels.push_back(L("Aligned"));
    def->enum_labels.push_back(L("Aligned back"));
    def->enum_labels.push_back(L("Back"));
    def->enum_labels.push_back(L("Random"));
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionEnum<SeamPosition>(spAligned));

    def = this->add("staggered_inner_seams", coBool);
    def->label = L("Staggered inner seams");
    def->tooltip = L("This option causes the inner seams to be shifted backwards based on their depth, forming a zigzag pattern.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));
    
    def = this->add("seam_gap", coFloatOrPercent);
    def->label = L("Seam gap");
    def->tooltip = L("In order to reduce the visibility of the seam in a closed loop extrusion, the loop is interrupted and shortened by a specified amount.\n"
                     "This amount can be specified in millimeters or as a percentage of the current extruder diameter. The default value for this parameter is 10%.");
    def->sidetext = L("mm or %");
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloatOrPercent(10,true));

    def = this->add("seam_slope_type", coEnum);
    def->label = L("Scarf joint seam (beta)");
    def->tooltip = L("Use scarf joint to minimize seam visibility and increase seam strength.");
    def->enum_keys_map = &ConfigOptionEnum<SeamScarfType>::get_enum_values();
    def->enum_values.push_back("none");
    def->enum_values.push_back("external");
    def->enum_values.push_back("all");
    def->enum_labels.push_back(L("None"));
    def->enum_labels.push_back(L("Contour"));
    def->enum_labels.push_back(L("Contour and hole"));
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionEnum<SeamScarfType>(SeamScarfType::None));

    def = this->add("seam_slope_conditional", coBool);
    def->label = L("Conditional scarf joint");
    def->tooltip = L("Apply scarf joints only to smooth perimeters where traditional seams do not conceal the seams at sharp corners effectively.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("scarf_angle_threshold", coInt);
    def->label = L("Conditional angle threshold");
    def->tooltip = L(
        "This option sets the threshold angle for applying a conditional scarf joint seam.\nIf the maximum angle within the perimeter loop "
        "exceeds this value (indicating the absence of sharp corners), a scarf joint seam will be used. The default value is 155°.");
    def->mode = comAdvanced;
    def->sidetext = "°";	// degrees, don't need translation
    def->min = 0;
    def->max = 180;
    def->set_default_value(new ConfigOptionInt(155));

    def = this->add("scarf_overhang_threshold", coPercent);
    def->label = L("Conditional overhang threshold");
    def->category = L("Quality");
    // xgettext:no-c-format, no-boost-format
    def->tooltip  = L("This option determines the overhang threshold for the application of scarf joint seams. If the unsupported portion "
                       "of the perimeter is less than this threshold, scarf joint seams will be applied. The default threshold is set at 40% "
                       "of the external wall's width. Due to performance considerations, the degree of overhang is estimated.");
    def->sidetext = "%";
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionPercent(40));

    def = this->add("scarf_joint_speed", coFloatOrPercent);
    def->label = L("Scarf joint speed");
    def->category = L("Quality");
    def->tooltip  = L(
        "This option sets the printing speed for scarf joints. It is recommended to print scarf joints at a slow speed (less than 100 "
         "mm/s). It's also advisable to enable 'Extrusion rate smoothing' if the set speed varies significantly from the speed of the "
         "outer or inner walls. If the speed specified here is higher than the speed of the outer or inner walls, the printer will default "
         "to the slower of the two speeds. When specified as a percentage (e.g., 80%), the speed is calculated based on the respective "
         "outer or inner wall speed. The default value is set to 100%.");
    def->sidetext = L("mm/s or %");
    def->min = 1;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloatOrPercent(100, true));

    def = this->add("scarf_joint_flow_ratio", coFloat);
    def->label = L("Scarf joint flow ratio");
    def->tooltip = L("This factor affects the amount of material for scarf joints.");
    def->mode = comDevelop;
    def->max = 2;
    def->set_default_value(new ConfigOptionFloat(1));

    def = this->add("seam_slope_start_height", coFloatOrPercent);
    def->label = L("Scarf start height");
    def->tooltip = L("Start height of the scarf.\n"
                     "This amount can be specified in millimeters or as a percentage of the current layer height. The default value for this parameter is 0.");
    def->sidetext = L("mm or %");
    def->ratio_over = "layer_height";
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloatOrPercent(0, false));

    def = this->add("seam_slope_entire_loop", coBool);
    def->label = L("Scarf around entire wall");
    def->tooltip = L("The scarf extends to the entire length of the wall.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("seam_slope_min_length", coFloat);
    def->label = L("Scarf length");
    def->tooltip = L("Length of the scarf. Setting this parameter to zero effectively disables the scarf.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(20));

    def = this->add("seam_slope_steps", coInt);
    def->label = L("Scarf steps");
    def->tooltip = L("Minimum number of segments of each scarf.");
    def->min = 1;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(10));

    def = this->add("seam_slope_inner_walls", coBool);
    def->label = L("Scarf joint for inner walls");
    def->tooltip = L("Use scarf joint for inner walls as well.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("role_based_wipe_speed", coBool);
    def->label = L("Role base wipe speed");
    def->tooltip = L("The wipe speed is determined by the speed of the current extrusion role. "
                     "e.g. if a wipe action is executed immediately following an outer wall extrusion, the speed of the outer wall extrusion will be utilized for the wipe action.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(true));
    
    def = this->add("wipe_on_loops", coBool);
    def->label = L("Wipe on loops");
    def->tooltip = L("To minimize the visibility of the seam in a closed loop extrusion, a small inward movement is executed before the extruder leaves the loop.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("wipe_before_external_loop", coBool);
    def->label = L("Wipe before external loop");
    def->tooltip = L("To minimize visibility of potential overextrusion at the start of an external perimeter when printing with "
                     "Outer/Inner or Inner/Outer/Inner wall print order, the de-retraction is performed slightly on the inside from the "
                     "start of the external perimeter. That way any potential over extrusion is hidden from the outside surface.\n\n"
                     "This is useful when printing with Outer/Inner or Inner/Outer/Inner wall print order as in these modes it is more likely "
                     "an external perimeter is printed immediately after a de-retraction move.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("wipe_speed", coFloatOrPercent);
    def->label = L("Wipe speed");
    def->tooltip = L("The wipe speed is determined by the speed setting specified in this configuration. "
                     "If the value is expressed as a percentage (e.g. 80%), it will be calculated based on the travel speed setting above. "
                     "The default value for this parameter is 80%.");
    def->sidetext = L("mm/s or %");
    def->ratio_over = "travel_speed";
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloatOrPercent(80,true));

    def = this->add("skirt_distance", coFloat);
    def->label = L("Skirt distance");
    def->tooltip = L("The distance from the skirt to the brim or the object.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min = 0;
    def->max = 60;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(2));

    def = this->add("skirt_start_angle", coFloat);
    def->label = L("Skirt start point");
    def->tooltip = L("Angle from the object center to skirt start point. Zero is the most right position, counter clockwise is positive angle.");
    def->sidetext = "°";	// degrees, don't need translation
    def->min = -180;
    def->max = 180;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(-135));

    def = this->add("skirt_height", coInt);
    def->label = L("Skirt height");
    def->tooltip = L("How many layers of skirt. Usually only one layer.");
    def->sidetext = L("layers");
    def->mode = comSimple;
    def->max = 10000;
    def->set_default_value(new ConfigOptionInt(1));
    
    def = this->add("single_loop_draft_shield", coBool);
    def->label = L("Single loop after first layer");
    def->tooltip = L("Limits the skirt/draft shield loops to one wall after the first layer. This is useful, on occasion, to conserve filament but may cause the draft shield/skirt to warp / crack.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("draft_shield", coEnum);
    def->label = L("Draft shield");
    def->tooltip = L("A draft shield is useful to protect an ABS or ASA print from warping and detaching from print bed due to wind draft. "
                     "It is usually needed only with open frame printers, i.e. without an enclosure.\n\n"
                     "Enabled = skirt is as tall as the highest printed object. Otherwise 'Skirt height' is used.\n"
                     "Note: With the draft shield active, the skirt will be printed at skirt distance from the object. "
                     "Therefore, if brims are active it may intersect with them. To avoid this, increase the skirt distance value.\n");
    def->enum_keys_map = &ConfigOptionEnum<DraftShield>::get_enum_values();
    def->enum_values.push_back("disabled");
    def->enum_values.push_back("enabled");
    def->enum_labels.push_back(L("Disabled"));
    def->enum_labels.push_back(L("Enabled"));
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionEnum<DraftShield>(dsDisabled));

    def = this->add("skirt_type", coEnum);
    def->label = L("Skirt type");
    def->full_label = L("Skirt type");
    def->tooltip = L("Combined - single skirt for all objects, Per object - individual object skirt.");
    def->enum_keys_map = &ConfigOptionEnum<SkirtType>::get_enum_values();
    def->enum_values.push_back("combined");
    def->enum_values.push_back("perobject");
    def->enum_labels.push_back(L("Combined"));
    def->enum_labels.push_back(L("Per object"));
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionEnum<SkirtType>(stCombined));
    
    def = this->add("skirt_loops", coInt);
    def->label = L("Skirt loops");
    def->full_label = L("Skirt loops");
    def->tooltip = L("Number of loops for the skirt. Zero means disabling skirt.");
    def->min = 0;
    def->max = 10;
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionInt(1));

    def = this->add("skirt_speed", coFloat);
    def->label = L("Skirt speed");
    def->full_label = L("Skirt speed");
    def->tooltip = L("Speed of skirt, in mm/s. Zero means use default layer extrusion speed.");
    def->min = 0;
    def->sidetext = "mm/s";	// milimeters per second, don't need translation
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(50.0));

    def = this->add("min_skirt_length", coFloat);
    def->label = L("Skirt minimum extrusion length");
    def->full_label = L("Skirt minimum extrusion length");
    def->tooltip = L("Minimum filament extrusion length in mm when printing the skirt. Zero means this feature is disabled.\n\n"
                     "Using a non-zero value is useful if the printer is set up to print without a prime line.\n"
                     "Final number of loops is not taking into account while arranging or validating objects distance. Increase loop number in such case.");
    def->min = 0;
    def->sidetext = "mm";	// milimeters, don't need translation
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.0));

    def = this->add("slow_down_layer_time", coFloats);
    def->label = L("Layer time");
    def->tooltip = L("The printing speed in exported G-code will be slowed down when the estimated layer time is "
                     "shorter than this value in order to get better cooling for these layers.");
    def->sidetext = "s";	// seconds, don't need translation
    def->min = 0;
    def->max = 1000;
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionFloats { 5.0f });

    def = this->add("minimum_sparse_infill_area", coFloat);
    def->label = L("Minimum sparse infill threshold");
    def->category = L("Strength");
    def->tooltip = L("Sparse infill area which is smaller than threshold value is replaced by internal solid infill.");
    def->sidetext = "mm²";	// square milimeters, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(15));

    // NeotkoLIBRE — 3-dic: interruptor VISIBLE (solo en LibreMode) que apaga el umbral de arriba.
    // Fuera de LibreMode no se ve ni se aplica: comportamiento de serie.
    def = this->add("neotko_disable_min_sparse_area", coBool);
    def->label = L("Disable minimum sparse infill threshold");
    def->category = L("Strength");
    def->tooltip = L("LibreMode only.\n"
                     "On: small sparse infill areas keep your sparse infill density\n"
                     "(they are NOT turned into internal solid infill).\n"
                     "Off: stock behaviour, areas below \"Minimum sparse infill threshold\"\n"
                     "become internal solid infill.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(true));

    // NEOTKO_SOLID_CONTINUITY_TAG — SolidContinuity.hpp. LibreMode; object / part / height range, never Global.
    def = this->add("neotko_force_solid_continuity", coBool);
    def->label = L("Force solid continuity");
    def->category = L("Strength");
    def->tooltip = L("LibreMode only, per object.\n"
                     "On: a layer that is solid all over is filled as ONE surface (as top surface),\n"
                     "with no seam and no inner walls following the outline of what rests on it.\n"
                     "It finds those layers by itself. Areas with sparse infill stay as they are:\n"
                     "use \"Insert solid layers\" to make them solid too.\n"
                     "With \"Only one wall on top surfaces\", the listed layers get one outer wall\n"
                     "and the other layers keep their normal walls.\n"
                     "Areas with a Sandwich sticker or Sandwich paint are left alone.\n"
                     "Off: stock behaviour.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("solid_infill_filament", coInt);
    def->gui_type = ConfigOptionDef::GUIType::i_enum_open;
    def->label = L("Solid infill");
    def->category = L("Extruders");
    def->tooltip = L("Filament to print solid infill.");
    def->min = 1;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(1));

    def = this->add("internal_solid_infill_line_width", coFloatOrPercent);
    def->label = L("Internal solid infill");
    def->category = L("Quality");
    def->tooltip = L("Line width of internal solid infill. If expressed as a %, it will be computed over the nozzle diameter.");
    def->sidetext = L("mm or %");
    def->ratio_over = "nozzle_diameter";
    def->min = 0;
    def->max = 1000;
    def->max_literal = 10;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloatOrPercent(0., false));

    def = this->add("internal_solid_infill_speed", coFloats);
    def->label = L("Internal solid infill");
    def->category = L("Speed");
    def->tooltip = L("Speed of internal solid infill, not the top and bottom surface.");
    def->sidetext = "mm/s";	// milimeters per second, don't need translation
    def->min = 1;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 100. });

    def = this->add("spiral_mode", coBool);
    def->label = L("Spiral vase");
    def->tooltip = L("Spiralize smooths out the z moves of the outer contour. "
                     "And turns a solid model into a single walled print with solid bottom layers. "
                     "The final generated model has no seam.");
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("spiral_mode_smooth", coBool);
    def->label = L("Smooth Spiral");
    def->tooltip = L("Smooth Spiral smooths out X and Y moves as well, "
                     "resulting in no visible seam at all, even in the XY directions on walls that are not vertical.");
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("spiral_mode_max_xy_smoothing", coFloatOrPercent);
    def->label = L("Max XY Smoothing");
    // xgettext:no-c-format, no-boost-format
    def->tooltip = L("Maximum distance to move points in XY to try to achieve a smooth spiral. "
                     "If expressed as a %, it will be computed over nozzle diameter.");
    def->sidetext = L("mm or %");
    def->ratio_over = "nozzle_diameter";
    def->min = 0;
    def->max = 1000;
    def->max_literal = 10;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloatOrPercent(200, true));

    def = this->add("spiral_starting_flow_ratio", coFloat);
    def->label = L("Spiral starting flow ratio");
    // xgettext:no-c-format, no-boost-format
    def->tooltip = L("Sets the starting flow ratio while transitioning from the last bottom layer to the spiral. "
                    "Normally the spiral transition scales the flow ratio from 0% to 100% during the first loop "
                    "which can in some cases lead to under extrusion at the start of the spiral.");
    def->min = 0;
    def->max = 1;
    def->set_default_value(new ConfigOptionFloat(0));
    def->mode = comAdvanced;

    def = this->add("spiral_finishing_flow_ratio", coFloat);
    def->label = L("Spiral finishing flow ratio");
    // xgettext:no-c-format, no-boost-format
    def->tooltip = L("Sets the finishing flow ratio while ending the spiral. "
                    "Normally the spiral transition scales the flow ratio from 100% to 0% during the last loop "
                    "which can in some cases lead to under extrusion at the end of the spiral.");
    def->min = 0;
    def->max = 1;
    def->set_default_value(new ConfigOptionFloat(0));
    def->mode = comAdvanced;

    def = this->add("timelapse_type", coEnum);
    def->label = L("Timelapse");
    def->tooltip = L("If smooth or traditional mode is selected, a timelapse video will be generated for each print. "
                     "After each layer is printed, a snapshot is taken with the chamber camera. "
                     "All of these snapshots are composed into a timelapse video when printing completes. "
                     "If smooth mode is selected, the toolhead will move to the excess chute after each layer is printed "
                     "and then take a snapshot. "
                     "Since the melt filament may leak from the nozzle during the process of taking a snapshot, "
                     "prime tower is required for smooth mode to wipe nozzle.");
    def->enum_keys_map = &ConfigOptionEnum<TimelapseType>::get_enum_values();
    def->enum_values.emplace_back("0");
    def->enum_values.emplace_back("1");
    def->enum_labels.emplace_back(L("Traditional"));
    def->enum_labels.emplace_back(L("Smooth"));
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionEnum<TimelapseType>(tlTraditional));

    def = this->add("standby_temperature_delta", coInt);
    def->label = L("Temperature variation");
    // TRN PrintSettings : "Ooze prevention" > "Temperature variation"
    def->tooltip = L("Temperature difference to be applied when an extruder is not active. "
                     "The value is not used when 'idle_temperature' in filament settings "
                     "is set to non-zero value.");
    def->sidetext = u8"∆\u2103";	// delta degrees Celsius, don't need translation
    def->min = -max_temp;
    def->max = max_temp;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(-5));

    def = this->add("preheat_time", coFloat);
    def->label = L("Preheat time");
    def->tooltip = L("To reduce the waiting time after tool change, Orca can preheat the next tool while the current tool is still in use. "
                     "This setting specifies the time in seconds to preheat the next tool. Orca will insert a M104 command to preheat the tool in advance.");
    def->sidetext = "s";	// seconds, don't need translation
    def->min = 0;
    def->max = 120;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(30.0));


    def = this->add("delta_temperature", coInt);
    def->label = L("Preheat delta temperature");
    def->tooltip = L("Allow user to set the Preheat temperature. If target temperature is 220 and Preheat delta temperature is -30, then "
                     "the preheat temperature will be 190");
    def->sidetext = "∆°C";
    def->min     = -50;
    def->max     = 50;
    def->mode     = comAdvanced;
    def->set_default_value(new ConfigOptionInt(0));


    // NEOTKO_TOOLSLEEP_TAG s294 — "Turn off unused hotends fully (0 C)".
    // Slice-time mirror of the app_config toggle of the same name, injected by the GUI in
    // Plater::priv::neotko_full_config(). comDevelop on purpose: this must never be rendered in a
    // Tab, so it can never be saved into (or conflict with) a Snapmaker profile.
    // Default off => stock behaviour, byte-identical gcode.
    def = this->add("neotko_idle_tool_power_down", coBool);
    def->label = L("Turn off unused hotends fully (slice-time)");
    def->tooltip = L("Internal: true while \"Turn off unused hotends fully\" is active. After a tool's "
                     "last use in the file, its standby M104 is rewritten to S0 instead of the idle "
                     "temperature, so it stops heating for the rest of the print.");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionBool(false));


    // NEOTKO_TOOLSLEEP_TAG s294 — "Extra Energy Save" (slice-time mirror, same as its sibling).
    // Widens the power-down rule to every park, and leans on Orca's own preheat backtrace to undo
    // it whenever the tool comes back too soon to be worth it. comDevelop; default off.
    // NEOTKO_PRINTORDER_TAG 2_49 — slice-time mirrors of «Print order (Experimental)».
    // Hidden (comDevelop), never saved in a profile. Default = stock, byte-identical G-code.
    def = this->add("neotko_print_order_manual", coBool);
    def->label = L("Manual print order (slice-time)");
    def->tooltip = L("Internal: true while LibreMode is on, so the numbers given to objects "
                     "in Print order are followed.");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("neotko_print_order_ranks", coInts);
    def->label = L("Print order numbers (slice-time)");
    def->tooltip = L("Internal: one number per object, in object list order. 0 = Free.");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionInts());

    def = this->add("neotko_print_order_part_ranks", coInts);
    def->label = L("Print order part numbers (slice-time)");
    def->tooltip = L("Internal: one number per part, objects in object list order. 0 = Free.");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionInts());

    def = this->add("neotko_idle_tool_deep_sleep", coBool);
    def->label = L("Extra Energy Save mode (slice-time)");
    def->tooltip = L("Internal: true while \"Extra Energy Save\" is active. Every parked tool is set "
                     "to S0, not only after its last use. The preheat backtrace removes the shutdown "
                     "again for any tool that returns within its preheat window, so a tool is only "
                     "left cold when there is time to bring it back.");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionBool(false));


    def = this->add("preheat_steps", coInt);
    def->label = L("Preheat steps");
    def->tooltip = L("Insert multiple preheat commands (e.g. M104.1). Only useful for Prusa XL. For other printers, please set it to 1.");
    //def->sidetext = "";
    def->min = 1;
    def->max = 10;
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionInt(1));


    def = this->add("machine_start_gcode", coString);
    def->label = L("Start G-code");
    def->tooltip = L("Start G-code when starting the entire print.");
    def->multiline = true;
    def->full_width = true;
    def->height = 12;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionString("G28 ; home all axes\nG1 Z5 F5000 ; lift nozzle\n"));

    def = this->add("filament_start_gcode", coStrings);
    def->label = L("Start G-code");
    def->tooltip = L("Start G-code when starting the printing of this filament.");
    def->multiline = true;
    def->full_width = true;
    def->height = 12;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionStrings { " " });

    def = this->add("single_extruder_multi_material", coBool);
    def->label = L("Single Extruder Multi Material");
    def->tooltip = L("Use single nozzle to print multi filament.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(true));

    def = this->add("manual_filament_change", coBool);
    def->label = L("Manual Filament Change");
    def->tooltip = L("Enable this option to omit the custom Change filament G-code only at the beginning of the print. "
                    "The tool change command (e.g., T0) will be skipped throughout the entire print. "
                    "This is useful for manual multi-material printing, where we use M600/PAUSE to trigger the manual filament change action.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("purge_in_prime_tower", coBool);
    def->label = L("Purge in prime tower");
    def->tooltip = L("Purge remaining filament into prime tower.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(true));

    def = this->add("enable_filament_ramming", coBool);
    def->label = L("Enable filament ramming");
    def->tooltip = L("Enable filament ramming");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(true));

    def = this->add("ramming_line_width_ratio", coFloat);
    def->label = L("Ramming line width ratio");
    def->tooltip = L(
        "This is used to decide the line width of wipe tower when ramming, ramming line width = [this ratio] * extruder * 1.25");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(2.0));

    def = this->add("enable_change_pressure_when_wiping", coBool);
    def->label = L("Enable change pressure advance when wiping");
    def->tooltip = L("If it's set to false, the pressure advance value will not be changed.");
    def->mode    = comAdvanced;
    def->set_default_value(new ConfigOptionBool(true));

    def = this->add("ramming_pressure_advance_value", coFloat);
    def->label = L("Pressure advance value when ramming");
    def->tooltip = L("Set_Pressure_advance [this value] when ramming on wipe tower");
    def->mode    = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.0));

    def = this->add("wipe_tower_no_sparse_layers", coBool);
    def->label = L("No sparse layers (beta)");
    def->tooltip = L("If enabled, the wipe tower will not be printed on layers with no tool changes. "
                    "On layers with a tool change, extruder will travel downward to print the wipe tower. "
                    "User is responsible for ensuring there is no collision with the print.");
    def->mode = comDevelop;
    def->readonly = true;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("single_extruder_multi_material_priming", coBool);
    def->label = L("Prime all printing extruders");
    def->tooltip = L("If enabled, all printing extruders will be primed at the front edge of the print bed at the start of the print.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("slice_closing_radius", coFloat);
    def->label = L("Slice gap closing radius");
    def->category = L("Quality");
    def->tooltip = L("Cracks smaller than 2x gap closing radius are being filled during the triangle mesh slicing. "
        "The gap closing operation may reduce the final print resolution, therefore it is advisable to keep the value reasonably low.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.049));

    def = this->add("slicing_mode", coEnum);
    def->label = L("Slicing Mode");
    def->category = L("Other");
    def->tooltip = L("Use \"Even-odd\" for 3DLabPrint airplane models. Use \"Close holes\" to close all holes in the model.");
    def->enum_keys_map = &ConfigOptionEnum<SlicingMode>::get_enum_values();
    def->enum_values.push_back("regular");
    def->enum_values.push_back("even_odd");
    def->enum_values.push_back("close_holes");
    def->enum_labels.push_back(L("Regular"));
    def->enum_labels.push_back(L("Even-odd"));
    def->enum_labels.push_back(L("Close holes"));
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionEnum<SlicingMode>(SlicingMode::Regular));

    def = this->add("enable_overlap_area_carving", coBool);
    def->label = L("Carve overlaps by per-layer slice area");
    def->category = L("Other");
    def->tooltip = L("When enabled, overlaps between multi-extruder parts are carved with the new "
                   "algorithm: on each layer, the part with the smaller slice area owns the overlap, "
                   "keeping small details intact inside larger bodies. Developer option.");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("z_offset", coFloat);
    def->label = L("Z offset");
    def->tooltip = L("This value will be added (or subtracted) from all the Z coordinates "
                   "in the output G-code. It is used to compensate for bad Z endstop position: "
                   "for example, if your endstop zero actually leaves the nozzle 0.3mm far "
                   "from the print bed, set this to -0.3 (or fix your endstop).");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0));
    
    def = this->add("enable_support", coBool);
    //BBS: remove material behind support
    def->label = L("Enable support");
    def->category = L("Support");
    def->tooltip = L("Enable support generation.");
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("support_type", coEnum);
    def->label = L("Type");
    def->category = L("Support");
    def->tooltip = L("Normal (auto) and Tree (auto) are used to generate support automatically. "
                     "If Normal (manual) or Tree (manual) is selected, only support enforcers are generated.");
    def->enum_keys_map = &ConfigOptionEnum<SupportType>::get_enum_values();
    def->enum_values.push_back("normal(auto)");
    def->enum_values.push_back("tree(auto)");
    def->enum_values.push_back("normal(manual)");
    def->enum_values.push_back("tree(manual)");
    // NEOTKO_WAVESUPPORT_TAG — WAVESUPPORT_PLAN.md Fase 2 (revised, s197): "NeoWave", its own Type
    // (not a support_style value under Normal — see PrintConfig.hpp SupportType comment for the
    // architecture rationale). Gated behind LibreMode — hidden from this combo's visible list when
    // LibreMode is off (Tab.cpp toggle_options(), same rebuild-the-combo pattern used elsewhere).
    def->enum_values.push_back("neowave");
    def->enum_labels.push_back(L("Normal (auto)"));
    def->enum_labels.push_back(L("Tree (auto)"));
    def->enum_labels.push_back(L("Normal (manual)"));
    def->enum_labels.push_back(L("Tree (manual)"));
    def->enum_labels.push_back(L("NeoWave"));
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionEnum<SupportType>(stNormalAuto));

    def = this->add("support_object_xy_distance", coFloat);
    def->label = L("Support/object xy distance");
    def->category = L("Support");
    def->tooltip = L("XY separation between an object and its support.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min = 0;
    def->max = 10;
    def->mode = comAdvanced;
    //Support with too small spacing may touch the object and difficult to remove.
    def->set_default_value(new ConfigOptionFloat(0.35));

    def = this->add("support_object_first_layer_gap", coFloat);
    def->label = L("Support/object first layer gap");
    def->category = L("Support");
    def->tooltip = L("XY separation between an object and its support at the first layer.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min = 0;
    def->max = 10;
    def->mode = comAdvanced;
    //Support with too small spacing may touch the object and difficult to remove.
    def->set_default_value(new ConfigOptionFloat(0.2));

    // NEOTKO_XOBJ_TAG s225 — cross-object support avoidance (A1).
    def = this->add("support_cross_object_avoidance", coBool);
    def->label = L("PerObject Support");
    def->category = L("Support");
    def->tooltip = L("Tree support avoids the other objects on the plate (and keeps the "
                     "support/object XY distance from them) instead of generating through them. "
                     "Useful when separate objects touch or overlap. Only active when printing "
                     "all objects at once (by layer).");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("support_angle", coFloat);
    def->label = L("Pattern angle");
    def->category = L("Support");
    def->tooltip = L("Use this setting to rotate the support pattern on the horizontal plane.");
    def->sidetext = "°";	// degrees, don't need translation
    def->min = 0;
    def->max = 359;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0));

    def = this->add("support_on_build_plate_only", coBool);
    def->label = L("On build plate only");
    def->category = L("Support");
    def->tooltip = L("Don't create support on model surface, only on build plate.");
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionBool(false));

    // BBS
    def           = this->add("support_critical_regions_only", coBool);
    def->label    = L("Support critical regions only");
    def->category = L("Support");
    def->tooltip  = L("Only create support for critical regions including sharp tail, cantilever, etc.");
    def->mode     = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("support_remove_small_overhang", coBool);
    def->label = L("Remove small overhangs");
    def->category = L("Support");
    def->tooltip = L("Remove small overhangs that possibly need no supports.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(true));

    // BBS: change type to common float.
    // It may be rounded to mulitple layer height when independent_support_layer_height is false.
    def = this->add("support_top_z_distance", coFloat);
    //def->gui_type = ConfigOptionDef::GUIType::f_enum_open;
    def->label = L("Top Z distance");
    def->min = 0;
    def->category = L("Support");
    def->tooltip = L("The Z gap between the top support interface and object.");
    def->sidetext = "mm";	// milimeters, don't need translation
//    def->min = 0;
#if 0
    //def->enum_values.push_back("0");
    //def->enum_values.push_back("0.1");
    //def->enum_values.push_back("0.2");
    //def->enum_labels.push_back(L("0 (soluble)"));
    //def->enum_labels.push_back(L("0.1 (semi-detachable)"));
    //def->enum_labels.push_back(L("0.2 (detachable)"));
#endif
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.2));

    def = this->add("support_bottom_z_distance", coFloat);
    def->label = L("Bottom Z distance");
    def->category = L("Support");
    def->tooltip = L("The Z gap between the bottom support interface and object.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.2));

    def = this->add("enforce_support_layers", coInt);
    //def->label = L("Enforce support for the first");
    def->category = L("Support");
    //def->tooltip = L("Generate support material for the specified number of layers counting from bottom, "
    //               "regardless of whether normal support material is enabled or not and regardless "
    //               "of any angle threshold. This is useful for getting more adhesion of objects "
    //               "having a very thin or poor footprint on the build plate.");
    def->sidetext = L("layers");
    //def->full_label = L("Enforce support for the first n layers");
    def->min = 0;
    def->max = 5000;
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionInt(0));

    def = this->add("support_filament", coInt);
    def->gui_type = ConfigOptionDef::GUIType::i_enum_open;
    def->label    = L("Support/raft base");
    def->category = L("Support");
    def->tooltip = L("Filament to print support base and raft. \"Default\" means no specific filament for support and current filament is used.");
    def->min = 0;
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionInt(0));

    def = this->add("support_interface_not_for_body",coBool);
    def->label    = L("Avoid interface filament for base");
    def->category = L("Support");
    def->tooltip = L("Avoid using support interface filament to print support base if possible.");
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionBool(true));

    def = this->add("support_line_width", coFloatOrPercent);
    def->label = L("Support");
    def->category = L("Quality");
    def->tooltip = L("Line width of support. If expressed as a %, it will be computed over the nozzle diameter.");
    def->sidetext = L("mm or %");
    def->ratio_over = "nozzle_diameter";
    def->min = 0;
    def->max = 1000;
    def->max_literal = 10;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloatOrPercent(0., false));

    def = this->add("support_interface_loop_pattern", coBool);
    def->label = L("Interface use loop pattern");
    def->category = L("Support");
    def->tooltip = L("Cover the top contact layer of the supports with loops. Disabled by default.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("support_interface_filament", coInt);
    def->gui_type = ConfigOptionDef::GUIType::i_enum_open;
    def->label    = L("Support/raft interface");
    def->category = L("Support");
    def->tooltip = L("Filament to print support interface. \"Default\" means no specific filament for support interface and current filament is used.");
    def->min = 0;
    // BBS
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionInt(0));

    auto support_interface_top_layers = def = this->add("support_interface_top_layers", coInt);
    def->gui_type = ConfigOptionDef::GUIType::i_enum_open;
    def->label = L("Top interface layers");
    def->category = L("Support");
    def->tooltip = L("Number of top interface layers.");
    def->sidetext = L("layers");
    def->min = 0;
    def->enum_values.push_back("0");
    def->enum_values.push_back("1");
    def->enum_values.push_back("2");
    def->enum_values.push_back("3");
    def->enum_labels.push_back("0");
    def->enum_labels.push_back("1");
    def->enum_labels.push_back("2");
    def->enum_labels.push_back("3");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(3));

    def = this->add("support_interface_bottom_layers", coInt);
    def->gui_type = ConfigOptionDef::GUIType::i_enum_open;
    def->label = L("Bottom interface layers");
    def->category = L("Support");
    def->tooltip = L("Number of bottom interface layers.");
    def->sidetext = L("layers");
    def->min = -1;
    def->enum_values.push_back("-1");
    append(def->enum_values, support_interface_top_layers->enum_values);
    def->enum_labels.push_back(L("Same as top"));
    append(def->enum_labels, support_interface_top_layers->enum_labels);
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(0));

    def = this->add("support_interface_spacing", coFloat);
    def->label = L("Top interface spacing");
    def->category = L("Support");
    def->tooltip = L("Spacing of interface lines. Zero means solid interface.\n"
                     "Force using solid interface when support ironing is enabled.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.5));

    //BBS
    def = this->add("support_bottom_interface_spacing", coFloat);
    def->label = L("Bottom interface spacing");
    def->category = L("Support");
    def->tooltip = L("Spacing of bottom interface lines. Zero means solid interface.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.5));

    def = this->add("support_interface_speed", coFloats);
    def->label = L("Support interface");
    def->category = L("Speed");
    def->tooltip = L("Speed of support interface.");
    def->sidetext = "mm/s";	// milimeters per second, don't need translation
    def->min = 1;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 80. });

    def = this->add("support_base_pattern", coEnum);
    def->label = L("Base pattern");
    def->category = L("Support");
    def->tooltip = L("Line pattern of support.");
    def->enum_keys_map = &ConfigOptionEnum<SupportMaterialPattern>::get_enum_values();
    def->enum_values.push_back("default");
    def->enum_values.push_back("rectilinear");
    def->enum_values.push_back("rectilinear-grid");
    def->enum_values.push_back("honeycomb");
    def->enum_values.push_back("lightning");
    def->enum_values.push_back("hollow");
    def->enum_labels.push_back(L("Default"));
    def->enum_labels.push_back(L("Rectilinear"));
    def->enum_labels.push_back(L("Rectilinear grid"));
    def->enum_labels.push_back(L("Honeycomb"));
    def->enum_labels.push_back(L("Lightning"));
    def->enum_labels.push_back(L("Hollow"));
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionEnum<SupportMaterialPattern>(smpDefault));

    def = this->add("support_interface_pattern", coEnum);
    def->label = L("Interface pattern");
    def->category = L("Support");
    def->tooltip = L("Line pattern of support interface. "
                     "Default pattern for non-soluble support interface is Rectilinear, "
                     "while default pattern for soluble support interface is Concentric.");
    def->enum_keys_map = &ConfigOptionEnum<SupportMaterialInterfacePattern>::get_enum_values();
    def->enum_values.push_back("auto");
    def->enum_values.push_back("rectilinear");
    def->enum_values.push_back("concentric");
    def->enum_values.push_back("rectilinear_interlaced");
    def->enum_values.push_back("grid");
    def->enum_values.push_back("wave"); // NEOTKO_WAVESUPPORT_TAG_UI — Fase 4b
    def->enum_labels.push_back(L("Default"));
    def->enum_labels.push_back(L("Rectilinear"));
    def->enum_labels.push_back(L("Concentric"));
    def->enum_labels.push_back(L("Rectilinear Interlaced"));
    def->enum_labels.push_back(L("Grid"));
    def->enum_labels.push_back(L("Wave (NeoWave roof)")); // NEOTKO_WAVESUPPORT_TAG_UI — Fase 4b
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionEnum<SupportMaterialInterfacePattern>(smipAuto));

    // NEOTKO_WAVESUPPORT_TAG_VARIANTS — Fase 4d: Wave roof SHAPE (1st level) + ORDER (2nd) + reverse.
    def = this->add("wavesupport_roof_pattern", coEnum);
    def->label = L("Wave roof shape");
    def->category = L("Support");
    def->tooltip = L("Shape of the NeoWave support roof. Concentric collapses nested rings inward "
                     "from the boundary (good for bridging over a hollow pillar). Wave sweeps open "
                     "arcs across the region, diffracting around concavities (better on irregular "
                     "roofs). Only used when the support type is NeoWave and the interface pattern is Wave.");
    def->enum_keys_map = &ConfigOptionEnum<SupportMaterialWaveRoofPattern>::get_enum_values();
    def->enum_values.push_back("concentric");
    def->enum_values.push_back("wave");
    def->enum_labels.push_back(L("Concentric"));
    def->enum_labels.push_back(L("Wave"));
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionEnum<SupportMaterialWaveRoofPattern>(smwrpWave));

    def = this->add("wavesupport_roof_order", coEnum);
    def->label = L("Wave roof order");
    def->category = L("Support");
    def->tooltip = L("Print order of the NeoWave roof fronts (the drawn shape is the same, only the "
                     "traversal changes). Smart minimises travels, ZigZag chains fronts into one "
                     "continuous path (fewer retractions), Monotonic keeps each front separate. "
                     "Only used when the support type is NeoWave and the interface pattern is Wave.");
    def->enum_keys_map = &ConfigOptionEnum<SupportMaterialWaveRoofOrder>::get_enum_values();
    def->enum_values.push_back("smart");
    def->enum_values.push_back("zigzag");
    def->enum_values.push_back("monotonic");
    def->enum_labels.push_back(L("Smart"));
    def->enum_labels.push_back(L("ZigZag"));
    def->enum_labels.push_back(L("Monotonic"));
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionEnum<SupportMaterialWaveRoofOrder>(smwroSmart));

    def = this->add("wavesupport_roof_reverse", coBool);
    def->label = L("Reverse wave roof order");
    def->category = L("Support");
    def->tooltip = L("Invert the print order of the NeoWave roof fronts. Controls whether the roof "
                     "is laid from the outer perimeter inward or from the centre outward — the "
                     "former lets the roof close over a hollow (perimeter-only) support pillar. "
                     "Only used when the support type is NeoWave and the interface pattern is Wave.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    // NEOTKO_WAVESUPPORT_TAG_ROOF — Fase 4: hollow NeoWave pillar.
    def = this->add("wavesupport_wall_loops", coInt);
    def->label = L("Hollow pillar walls");
    def->category = L("Support");
    def->tooltip = L("Number of perimeter walls of the NeoWave support body, printed with NO infill "
                     "(a hollow pillar) so a wave roof can cap a lightweight support. 0 keeps the "
                     "normal solid support body. The first layer stays solid for bed adhesion. "
                     "Only used when the support type is NeoWave and the interface pattern is Wave.");
    def->min = 0;
    def->max = 10;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(0));

    // NEOTKO_NEOWEAVE_CONTACT_TAG — WAVESUPPORT_PLAN.md Fase 5 (Mecanismo 2).
    def = this->add("support_neoweave_enabled", coBool);
    def->label = L("Neoweave contact layer");
    def->category = L("Support");
    def->tooltip = L("Oscillate the object's first layer resting on a support roof up and down in Z "
                     "(the printed colour/pattern is untouched — only the Z path waves), creating "
                     "intermittent contact so the object separates from the support more easily. "
                     "Applies to every bottom-bridge surface over support, independent of any painted "
                     "Sandwich zone. Real bridges over air are also affected — leave off if the model "
                     "has unsupported bridges you don't want waved.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("support_neoweave_amplitude", coFloat);
    def->label = L("Neoweave Z amplitude");
    def->category = L("Support");
    def->tooltip = L("Peak upward Z deviation of the contact wave. Valleys touch the roof, crests "
                     "lift into air. Typical: 0.05-0.2 mm. Keep at or below half the layer height.");
    def->sidetext = "mm";
    def->min = 0;
    def->max = 2.0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.1));

    def = this->add("support_neoweave_period", coFloat);
    def->label = L("Neoweave oscillation period");
    def->category = L("Support");
    def->tooltip = L("Distance between wave crests along each printed line. Smaller = finer wave. "
                     "Floored internally to about one line width (a finer wave is unprintable). "
                     "0 = auto (line width).");
    def->sidetext = "mm";
    def->min = 0;
    def->max = 10.0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.6));

    def = this->add("support_base_pattern_spacing", coFloat);
    def->label = L("Base pattern spacing");
    def->category = L("Support");
    def->tooltip = L("Spacing between support lines.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(2.5));

    def = this->add("support_expansion", coFloat);
    def->label = L("Normal Support expansion");
    def->category = L("Support");
    def->tooltip = L("Expand (+) or shrink (-) the horizontal span of normal support.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0));

    def = this->add("support_speed", coFloats);
    def->label = L("Support");
    def->category = L("Speed");
    def->tooltip = L("Speed of support.");
    def->sidetext = "mm/s";	// milimeters per second, don't need translation
    def->min = 1;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 80. });

    def = this->add("support_style", coEnum);
    def->label = L("Style");
    def->category = L("Support");
    def->tooltip = L("Style and shape of the support. For normal support, projecting the supports into a regular grid "
                     "will create more stable supports (default), while snug support towers will save material and reduce "
                     "object scarring.\n"
                     "For tree support, slim and organic style will merge branches more aggressively and save "
                     "a lot of material (default organic), while hybrid style will create similar structure to normal support "
                     "under large flat overhangs.");
    def->enum_keys_map = &ConfigOptionEnum<SupportMaterialStyle>::get_enum_values();
    def->enum_values.push_back("default");
    def->enum_values.push_back("grid");
    def->enum_values.push_back("snug");
    def->enum_values.push_back("organic");
    def->enum_values.push_back("tree_slim");
    def->enum_values.push_back("tree_strong");
    def->enum_values.push_back("tree_hybrid");
    def->enum_labels.push_back(L("Default (Grid/Organic)"));
    def->enum_labels.push_back(L("Grid"));
    def->enum_labels.push_back(L("Snug"));
    def->enum_labels.push_back(L("Organic"));
    def->enum_labels.push_back(L("Tree Slim"));
    def->enum_labels.push_back(L("Tree Strong"));
    def->enum_labels.push_back(L("Tree Hybrid"));

    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionEnum<SupportMaterialStyle>(smsDefault));

    def = this->add("independent_support_layer_height", coBool);
    def->label = L("Independent support layer height");
    def->category = L("Support");
    def->tooltip = L("Support layer uses layer height independent with object layer. This is to support customizing z-gap and save print time. "
                     "This option will be invalid when the prime tower is enabled.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("support_threshold_angle", coInt);
    def->label = L("Threshold angle");
    def->category = L("Support");
    def->tooltip = L("Support will be generated for overhangs whose slope angle is below the threshold.");
    def->sidetext = "°";	// degrees, don't need translation
    def->min = 0;
    def->max = 90;
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionInt(30));

    def = this->add("support_threshold_overlap", coFloatOrPercent);
    def->label = L("Threshold overlap");
    def->category = L("Support");
    def->tooltip = L("If threshold angle is zero, support will be generated for overhangs whose overlap is below the threshold. The smaller this value is, the steeper the overhang that can be printed without support.");
    def->sidetext = L("mm or %");
    def->min = 0;
    def->max = 100;
    def->max_literal = 0.5;
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionFloatOrPercent(50., true));

    def = this->add("tree_support_branch_angle", coFloat);
    def->label = L("Tree support branch angle");
    def->category = L("Support");
    def->tooltip = L("This setting determines the maximum overhang angle that the branches of tree support are allowed to make. "
                     "If the angle is increased, the branches can be printed more horizontally, allowing them to reach farther.");
    def->sidetext = "°";	// degrees, don't need translation
    def->min = 0;
    def->max = 60;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(40.));

    def = this->add("tree_support_branch_angle_organic", coFloat);
    def->label = L("Tree support branch angle");
    def->category = L("Support");
    def->tooltip = L("This setting determines the maximum overhang angle that the branches of tree support are allowed to make. "
                     "If the angle is increased, the branches can be printed more horizontally, allowing them to reach farther.");
    def->sidetext = "°";	// degrees, don't need translation
    def->min = 0;
    def->max = 60;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(40.));

    def = this->add("tree_support_angle_slow", coFloat);
    def->label = L("Preferred Branch Angle");
    def->category = L("Support");
    // TRN PrintSettings: "Organic supports" > "Preferred Branch Angle"
    def->tooltip = L("The preferred angle of the branches, when they do not have to avoid the model. "
                     "Use a lower angle to make them more vertical and more stable. Use a higher angle for branches to merge faster.");
    def->sidetext = "°";	// degrees, don't need translation
    def->min = 10;
    def->max = 85;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(25));

    def           = this->add("tree_support_branch_distance", coFloat);
    def->label    = L("Tree support branch distance");
    def->category = L("Support");
    def->tooltip  = L("This setting determines the distance between neighboring tree support nodes.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min      = 1.0;
    def->max      = 10;
    def->mode     = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(5.));

    def           = this->add("tree_support_branch_distance_organic", coFloat);
    def->label    = L("Tree support branch distance");
    def->category = L("Support");
    def->tooltip  = L("This setting determines the distance between neighboring tree support nodes.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min      = 1.0;
    def->max      = 10;
    def->mode     = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(1.));

    def = this->add("tree_support_top_rate", coPercent);
    def->label = L("Branch Density");
    def->category = L("Support");
    // TRN PrintSettings: "Organic supports" > "Branch Density"
    def->tooltip = L("Adjusts the density of the support structure used to generate the tips of the branches. "
                     "A higher value results in better overhangs but the supports are harder to remove, "
                     "thus it is recommended to enable top support interfaces instead of a high branch density value "
                     "if dense interfaces are needed.");
    def->sidetext = "%";
    def->min = 5;
    def->max_literal = 35;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionPercent(30));

    def = this->add("tree_support_adaptive_layer_height", coBool);
    def->label = L("Adaptive layer height");
    def->category = L("Quality");
    def->tooltip = L("Enabling this option means the height of tree support layer except the first will be automatically calculated.");
    def->set_default_value(new ConfigOptionBool(1));
    
    def = this->add("tree_support_auto_brim", coBool);
    def->label = L("Auto brim width");
    def->category = L("Quality");
    def->tooltip = L("Enabling this option means the width of the brim for tree support will be automatically calculated.");
    def->set_default_value(new ConfigOptionBool(1));
    
    def = this->add("tree_support_brim_width", coFloat);
    def->label = L("Tree support brim width");
    def->category = L("Quality");
    def->min      = 0.0;
    def->tooltip = L("Distance from tree branch to the outermost brim line.");
    def->set_default_value(new ConfigOptionFloat(3));

    def = this->add("tree_support_tip_diameter", coFloat);
    def->label = L("Tip Diameter");
    def->category = L("Support");
    // TRN PrintSettings: "Organic supports" > "Tip Diameter"
    def->tooltip = L("Branch tip diameter for organic supports.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min = 0.1f;
    def->max = 100.f;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.8));

    def           = this->add("tree_support_branch_diameter", coFloat);
    def->label    = L("Tree support branch diameter");
    def->category = L("Support");
    def->tooltip  = L("This setting determines the initial diameter of support nodes.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min      = 1.0;
    def->max      = 10;
    def->mode     = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(5.));

    def = this->add("tree_support_branch_diameter_angle", coFloat);
    // TRN PrintSettings: #lmFIXME 
    def->label = L("Branch Diameter Angle");
    def->category = L("Support");
    // TRN PrintSettings: "Organic supports" > "Branch Diameter Angle"
    def->tooltip = L("The angle of the branches' diameter as they gradually become thicker towards the bottom. "
                     "An angle of 0 will cause the branches to have uniform thickness over their length. "
                     "A bit of an angle can increase stability of the organic support.");
    def->sidetext = "°";	// degrees, don't need translation
    def->min = 0;
    def->max = 15;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(5));

    def           = this->add("tree_support_branch_diameter_organic", coFloat);
    def->label    = L("Tree support branch diameter");
    def->category = L("Support");
    def->tooltip  = L("This setting determines the initial diameter of support nodes.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min      = 1.0;
    def->max      = 10;
    def->mode     = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(2.));

    def = this->add("tree_support_wall_count", coInt);
    def->label = L("Support wall loops");
    def->category = L("Support");
    def->tooltip = L("This setting specifies the count of support walls in the range of [0,2]. 0 means auto.");
    def->min = 0;
    def->max = 2;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(0));

    def = this->add("tree_support_with_infill", coBool);
    def->label = L("Tree support with infill");
    def->category = L("Support");
    def->tooltip = L("This setting specifies whether to add infill inside large hollows of tree support.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));
    
    def = this->add("support_ironing", coBool);
    def->label = L("Ironing Support Interface");
    def->category = L("Support");
    def->tooltip = L("Ironing is using small flow to print on same height of support interface again to make it more smooth. "
                     "This setting controls whether support interface being ironed. When enabled, support interface will be extruded as solid too.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def                = this->add("support_ironing_pattern", coEnum);
    def->label         = L("Support Ironing Pattern");
    def->tooltip       = L("The pattern that will be used when ironing.");
    def->category      = L("Support");
    def->enum_keys_map = &ConfigOptionEnum<InfillPattern>::get_enum_values();
    def->enum_values.push_back("rectilinear");
    def->enum_values.push_back("concentric");
    def->enum_labels.push_back(L("Rectilinear"));
    def->enum_labels.push_back(L("Concentric"));
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionEnum<InfillPattern>(ipRectilinear));
    
    def = this->add("support_ironing_flow", coPercent);
    def->label = L("Support Ironing flow");
    def->category = L("Support");
    def->tooltip = L("The amount of material to extrude during ironing. Relative to flow of normal support interface layer height. "
                     "Too high value results in overextrusion on the surface.");
    def->sidetext = "%";
    def->ratio_over = "layer_height";
    def->min = 0;
    def->max = 100;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionPercent(10));

    def = this->add("support_ironing_spacing", coFloat);
    def->label = L("Support Ironing line spacing");
    def->category = L("Support");
    def->tooltip = L("The distance between the lines of ironing.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min = 0;
    def->max = 1;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.1));

    def = this->add("activate_chamber_temp_control",coBools);
    def->label = L("Activate temperature control");
    def->tooltip = L("Enable this option for automated chamber temperature control. "
                     "This option activates the emitting of an M191 command before the \"machine_start_gcode\"\n which sets the chamber temperature and waits until it is reached. "
                     "In addition, it emits an M141 command at the end of the print to turn off the chamber heater, if present.\n\n"
                     "This option relies on the firmware supporting the M191 and M141 commands either via macros or natively and is usually used when an active chamber heater is installed.");
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionBools{false});

    def = this->add("chamber_temperature", coInts);
    def->label = L("Chamber temperature");
    def->tooltip = L("For high-temperature materials like ABS, ASA, PC, and PA, a higher chamber temperature can help "
                     "suppress or reduce warping and potentially lead to higher interlayer bonding strength. "
                     "However, at the same time, a higher chamber temperature will reduce the efficiency of air "
                     "filtration for ABS and ASA.\n\n"
                     "For PLA, PETG, TPU, PVA, and other low-temperature materials, this option should be disabled "
                     "(set to 0) as the chamber temperature should be low to avoid extruder clogging caused by "
                     "material softening at the heat break.\n\n"
                     "If enabled, this parameter also sets a G-code variable named chamber_temperature, which can be "
                     "used to pass the desired chamber temperature to your print start macro, or a heat soak macro "
                     "like this: PRINT_START (other variables) CHAMBER_TEMP=[chamber_temperature]. "
                     "This may be useful if your printer does not support M141/M191 commands, or if you desire "
                     "to handle heat soaking in the print start macro if no active chamber heater is installed."
                    );
    def->sidetext = u8"\u2103" /* °C */;	// degrees Celsius, don't need translation
    def->full_label = L("Chamber temperature");
    def->min = 0;
    def->max = max_temp;
    def->set_default_value(new ConfigOptionInts{0});

    def = this->add("nozzle_temperature", coInts);
    def->label = L("Other layers");
    def->tooltip = L("Nozzle temperature for layers after the initial one.");
    def->sidetext = u8"\u2103" /* °C */;	// degrees Celsius, don't need translation
    def->full_label = L("Nozzle temperature");
    def->min = 0;
    def->max = max_temp;
    def->set_default_value(new ConfigOptionInts { 200 });

    def = this->add("nozzle_temperature_range_low", coInts);
    def->label = L("Min");
    //def->tooltip = L("");
    def->sidetext = u8"\u2103" /* °C */;	// degrees Celsius, don't need translation
    def->min = 0;
    def->max = max_temp;
    def->set_default_value(new ConfigOptionInts { 190 });

    def = this->add("nozzle_temperature_range_high", coInts);
    def->label = L("Max");
    //def->tooltip = L("");
    def->sidetext = u8"\u2103" /* °C */;	// degrees Celsius, don't need translation
    def->min = 0;
    def->max = max_temp;
    def->set_default_value(new ConfigOptionInts { 240 });

    def = this->add("head_wrap_detect_zone", coPoints);
    def->label = "Head wrap detect zone"; //do not need translation
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionPoints{});

    def = this->add("detect_thin_wall", coBool);
    def->label = L("Detect thin wall");
    def->category = L("Strength");
    def->tooltip = L("Detect thin wall which can't contain two line width. And use single line to print. "
                     "Maybe printed not very well, because it's not closed loop.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("change_filament_gcode", coString);
    def->label = L("Change filament G-code");
    def->tooltip = L("This G-code is inserted when filament is changed, including T commands to trigger tool change.");
    def->multiline = true;
    def->full_width = true;
    def->height = 5;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionString());

    def = this->add("change_extrusion_role_gcode", coString);
    def->label = L("Change extrusion role G-code");
    def->tooltip = L("This G-code is inserted when the extrusion role is changed.");
    def->multiline = true;
    def->full_width = true;
    def->height = 5;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionString());

    def = this->add("top_surface_line_width", coFloatOrPercent);
    def->label = L("Top surface");
    def->category = L("Quality");
    def->tooltip = L("Line width for top surfaces. If expressed as a %, it will be computed over the nozzle diameter.");
    def->sidetext = L("mm or %");
    def->ratio_over = "nozzle_diameter";
    def->min = 0;
    def->max = 1000;
    def->max_literal = 10;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloatOrPercent(0., false));

    def = this->add("top_surface_speed", coFloats);
    def->label = L("Top surface");
    def->category = L("Speed");
    def->tooltip = L("Speed of top surface infill which is solid.");
    def->sidetext = "mm/s";	// milimeters per second, don't need translation
    def->min = 1;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 100. });

    // Upstream Snapmaker 2.4.2 — paint penetration (from Bambu Studio c782fbb8).
    def = this->add("top_color_penetration_layers", coInt);
    def->label = L("Top paint penetration layers");
    def->category = L("Strength");
    def->sidetext = L("layers");
    def->tooltip = L("This is  the number of layers of top paint penetration.");
    def->min = 0;
    def->set_default_value(new ConfigOptionInt(4));

    def = this->add("top_shell_layers", coInt);
    def->label = L("Top shell layers");
    def->category = L("Strength");
    def->sidetext = L("layers"); // ORCA add side text
    def->tooltip = L("This is the number of solid layers of top shell, including the top "
                     "surface layer. When the thickness calculated by this value is thinner "
                     "than top shell thickness, the top shell layers will be increased.");
    def->full_label = L("Top solid layers");
    def->min = 0;
    def->set_default_value(new ConfigOptionInt(4));

    def = this->add("top_shell_thickness", coFloat);
    def->label = L("Top shell thickness");
    def->category = L("Strength");
    def->tooltip = L("The number of top solid layers is increased when slicing if the thickness calculated by top shell layers is "
                     "thinner than this value. This can avoid having too thin shell when layer height is small. 0 means that "
                     "this setting is disabled and thickness of top shell is absolutely determined by top shell layers.");
    def->full_label = L("Top shell thickness");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min = 0;
    def->set_default_value(new ConfigOptionFloat(0.6));

    def = this->add("top_surface_density", coPercent);
    def->label = L("Top surface density");
    def->category = L("Strength");
    def->tooltip = L("Density of top surface layer. A value of 100% creates a fully solid, smooth top layer. "
                     "Reducing this value results in a textured top surface, according to the chosen top surface pattern. "
                     "A value of 0% will result in only the walls on the top layer being created. "
                     "Intended for aesthetic or functional purposes, not to fix issues such as over-extrusion.");
    def->sidetext = ("%");
    def->min = 0;
    def->max = 100;
    def->set_default_value(new ConfigOptionPercent(100));

    def           = this->add("bottom_surface_density", coPercent);
    def->label    = L("Bottom surface density");
    def->category = L("Strength");
    def->tooltip = L("Density of the bottom surface layer. "
                     "Intended for aesthetic or functional purposes, not to fix issues such as over-extrusion.\n"
                     "WARNING: Lowering this value may negatively affect bed adhesion.");
    def->sidetext = ("%");
    def->min      = 10;
    def->max      = 100;
    def->set_default_value(new ConfigOptionPercent(100));


    def = this->add("travel_speed", coFloats);
    def->label = L("Travel");
    def->tooltip = L("Speed of travel which is faster and without extrusion.");
    def->sidetext = "mm/s";	// milimeters per second, don't need translation
    def->min = 1;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 120. });

    def = this->add("travel_speed_z", coFloat);
    //def->label = L("Z travel");
    //def->tooltip = L("Speed of vertical travel along z axis. "
    //                 "This is typically lower because build plate or gantry is hard to be moved. "
    //                 "Zero means using travel speed directly in G-code, but will be limited by printer's ability when run G-code.");
    def->sidetext = "mm/s";	// milimeters per second, don't need translation
    def->min = 0;
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionFloat(0.));

    def = this->add("wipe", coBools);
    def->label = L("Wipe while retracting");
    def->tooltip = L("Move nozzle along the last extrusion path when retracting to clean any leaked material on the nozzle. "
                     "This can minimize blobs when printing a new part after traveling.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBools { false });

    def = this->add("wipe_distance", coFloats);
    def->label = L("Wipe Distance");
    def->tooltip = L("Describe how long the nozzle will move along the last path when retracting.\n\n"
                     "Depending on how long the wipe operation lasts, how fast and long the extruder/filament retraction settings are, "
                     "a retraction move may be needed to retract the remaining filament.\n\n"
                     "Setting a value in the retract amount before wipe setting below will perform any excess retraction before the wipe, else it will be performed after.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats { 1. });

    def = this->add("enable_prime_tower", coBool);
    def->label = L("Enable");
    def->tooltip = L("The wiping tower can be used to clean up the residue on the nozzle and stabilize the chamber pressure inside the nozzle, "
                    "in order to avoid appearance defects when printing objects.");
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("enable_tower_interface_features", coBool);
    def->label = L("Enable tower interface features");
    def->tooltip = L("Enable optimized prime tower interface behavior when different materials meet.");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("enable_tower_interface_cooldown_during_tower", coBool);
    def->label = L("Cool down from interface boost during prime tower");
    def->tooltip = L("When interface-layer temperature boost is active, set the nozzle back to print temperature at the start of the prime tower so it cools down during the tower.");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("flush_volumes_vector", coFloats);
    // BBS: remove _L()
    def->label = ("Purging volumes - load/unload volumes");
    //def->tooltip = L("This vector saves required volumes to change from/to each tool used on the "
    //                 "wipe tower. These values are used to simplify creation of the full purging "
    //                 "volumes below.");

    // BBS: change 70.f => 140.f
    def->set_default_value(new ConfigOptionFloats { 140.f, 140.f, 140.f, 140.f, 140.f, 140.f, 140.f, 140.f });

    def = this->add("flush_volumes_matrix", coFloats);
    def->label = L("Purging volumes");
    //def->tooltip = L("This matrix describes volumes (in cubic milimetres) required to purge the"
    //                 " new filament on the wipe tower for any given pair of tools.");
    // BBS: change 140.f => 280.f
    def->set_default_value(new ConfigOptionFloats {   0.f, 280.f, 280.f, 280.f,
                                                    280.f,   0.f, 280.f, 280.f,
                                                    280.f, 280.f,   0.f, 280.f,
                                                    280.f, 280.f, 280.f,   0.f });

    def = this->add("flush_multiplier", coFloat);
    def->label = L("Flush multiplier");
    def->tooltip = L("The actual flushing volumes is equal to the flush multiplier multiplied by the flushing volumes in the table.");
    //def->sidetext = "";
    def->set_default_value(new ConfigOptionFloat(0.3));

    // BBS
    def = this->add("prime_volume", coFloat);
    def->label = L("Prime volume");
    def->tooltip = L("The volume of material to prime extruder on tower.");
    def->sidetext = u8"mm³";	// cubic milimeters, don't need translation
    def->min = 1.0;
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionFloat(45.));

    def = this->add("wipe_tower_x", coFloats);
    //def->label = L("Position X");
    //def->tooltip = L("X coordinate of the left front corner of a wipe tower.");
    //def->sidetext = "mm";	// milimeters, don't need translation
    def->mode = comDevelop;
    // BBS: change data type to floats to add partplate logic
    def->set_default_value(new ConfigOptionFloats{ 15. });

    def = this->add("wipe_tower_y", coFloats);
    //def->label = L("Position Y");
    //def->tooltip = L("Y coordinate of the left front corner of a wipe tower.");
    //def->sidetext = "mm";	// milimeters, don't need translation
    def->mode = comDevelop;
    // BBS: change data type to floats to add partplate logic
    def->set_default_value(new ConfigOptionFloats{ 220. });

    def = this->add("prime_tower_width", coFloat);
    def->label = L("Width");
    def->tooltip = L("Width of the prime tower.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min = 2.0;
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionFloat(60.));

    def = this->add("wipe_tower_rotation_angle", coFloat);
    def->label = L("Wipe tower rotation angle");
    def->tooltip = L("Wipe tower rotation angle with respect to X axis.");
    def->sidetext = "°";	// degrees, don't need translation
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.));

    def = this->add("prime_tower_brim_width", coFloat);
    def->label = L("Brim width");
    def->tooltip = L("Width of the brim.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->mode = comAdvanced;
    def->min = 0.;
    def->set_default_value(new ConfigOptionFloat(3.));

    def = this->add("prime_tower_brim_chamfer", coBool);
    def->label = L("Brim chamfer");
    def->tooltip = L("Enable gradual layer-by-layer reduction of the brim around the prime tower. "
                     "This creates a chamfered/tapered effect, reducing material usage while "
                     "maintaining first layer adhesion.");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionBool(true));

    def = this->add("prime_tower_brim_chamfer_max_width", coFloat);
    def->label = L("Max chamfer width");
    def->tooltip = L("Maximum width of the chamfer zone measured from the tower perimeter. "
                     "The brim will reduce within this distance. Larger values create a more "
                     "gradual taper but take more layers to complete.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->mode = comDevelop;
    def->min = 0.;
    def->set_default_value(new ConfigOptionFloat(4.0));

    def = this->add("wipe_tower_cone_angle", coFloat);
    def->label = L("Stabilization cone apex angle");
    def->tooltip = L("Angle at the apex of the cone that is used to stabilize the wipe tower. "
                     "Larger angle means wider base.");
    def->sidetext = "°";	// degrees, don't need translation
    def->mode = comAdvanced;
    def->min = 0.;
    def->max = 90.;
    def->set_default_value(new ConfigOptionFloat(30.0));
    
    def = this->add("wipe_tower_max_purge_speed", coFloat);
    def->label = L("Max speed");
    def->tooltip = L("The maximum printing speed on the prime tower excluding ramming.");
    def->sidetext = "mm/s";	// milimeters per second, don't need translation
    def->mode = comAdvanced;
    def->min = 10;
    def->set_default_value(new ConfigOptionFloat(90.));

    def = this->add("wipe_tower_wall_type", coEnum);
    def->label = L("Wall type");
    def->tooltip = L("Wipe tower outer wall type.\n"
                    "1. Rectangle: The default wall type, a rectangle with fixed width and height.\n"
                    "2. Cone: A cone with a fillet at the bottom to help stabilize the wipe tower.\n"
                    "3. Rib: Adds four ribs to the tower wall for enhanced stability.");
    def->enum_keys_map = &ConfigOptionEnum<WipeTowerWallType>::get_enum_values();
    def->enum_values.emplace_back("rectangle");
    def->enum_values.emplace_back("cone");
    def->enum_values.emplace_back("rib");
    def->enum_labels.emplace_back("Rectangle");
    def->enum_labels.emplace_back("Cone");
    def->enum_labels.emplace_back("Rib");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionEnum<WipeTowerWallType>(wtwRectangle));

    def           = this->add("wipe_tower_extra_rib_length", coFloat);
    def->label    = L("Extra rib length");
    def->tooltip  = L("Positive values can increase the size of the rib wall, while negative values can reduce the size. "
                       "However, the size of the rib wall can not be smaller than that determined by the cleaning volume.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->max      = 300;
    def->mode     = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0));

    def           = this->add("wipe_tower_rib_width", coFloat);
    def->label    = L("Rib width");
    def->tooltip  = L("Rib width.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->mode     = comAdvanced;
    def->min      = 0;
    def->set_default_value(new ConfigOptionFloat(8));

    def          = this->add("wipe_tower_fillet_wall", coBool);
    def->label   = L("Fillet wall");
    def->tooltip = L("The wall of prime tower will fillet.");
    def->mode    = comAdvanced;
    def->set_default_value(new ConfigOptionBool(true));

    def = this->add("wipe_tower_filament", coInt);
    def->gui_type = ConfigOptionDef::GUIType::i_enum_open;
    def->label = L("Wipe tower");
    def->category = L("Extruders");
    def->tooltip = L("The extruder to use when printing perimeter of the wipe tower. "
                     "Set to 0 to use the one that is available (non-soluble would be preferred).");
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(0));

    def          = this->add("wipe_tower_wall_gap", coBool);
    def->label   = L("Wall gap");
    def->tooltip = L("Create small gaps in the wipe tower outer wall at tool change entry points. "
                     "The first extrusion path after a filament change will enter through the gap, "
                     "leaving the filament blob on the gap edge instead of on the outer wall surface.");
    def->mode    = comAdvanced;
    def->set_default_value(new ConfigOptionBool(true));


    // ===== NEOTKO SANDWICH ENGINE config defs (Fase 2) — Neoweaving/MicroStitch/Libre
    // dropped (Tier B); multipass_prime_volume already defined (#3). =====

    def = this->add("penultimate_solid_infill_density", coPercent);
    def->label = L("Penultimate solid infill density");
    def->category = L("Strength");
    def->tooltip = L("Density of the solid infill layer immediately preceding the top layers. "
                     "Allows for a smoother transition between sparse infill and solid top surfaces.");
    def->sidetext = L("%");
    def->min = 0;
    def->max = 100;
    def->set_default_value(new ConfigOptionPercent(100));

    def = this->add("penultimate_top_layers", coInt);
    def->label = L("Penultimate top layers");
    def->category = L("Strength");
    def->tooltip = L("Number of solid infill layers immediately below the top surface layers. "
                     "These use reduced density for smoother transition and faster printing.");
    def->min = 0;
    def->max = 20;
    def->set_default_value(new ConfigOptionInt(0));

    def = this->add("penultimate_infill_speed", coFloat);
    def->label = L("Penultimate infill speed");
    def->category = L("Speed");
    def->tooltip = L("Speed for penultimate solid infill layers (layers below top surface). "
                     "If set to 0, uses top_surface_speed instead.");
    def->sidetext = L("mm/s");
    def->min = 0;
    def->set_default_value(new ConfigOptionFloat(50));
    // NEOTKO_MULTIPASS_TAG_END

    // NeotkoLIBRE — s133: slice-time mirror of the LibreMode active state. Injected by the GUI
    // at background_process.apply (Plater). Hidden/dev; default off → stock behaviour.
    def = this->add("neotko_libre_mode", coBool);
    def->label = L("Neotko LibreMode (slice-time)");
    def->tooltip = L("Internal: true while LibreMode is active, so the slicer can relax bed/boundary "
                     "checks for intentionally floating objects. Carries no bridge-infill behaviour.");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionBool(false));

    // NEOTKO_GRAVITY_TAG s226 — slice-time mirror of the "True Objects" toggle (app_config
    // "neotko_true_objects"). Hidden/dev; default off → stock behaviour byte-identical.
    def = this->add("neotko_true_objects", coBool);
    def->label = L("Neotko True Objects mode (slice-time)");
    def->tooltip = L("Internal: true while True Objects mode is active. The slicer then measures what "
                     "is really underneath each surface (the bed, this object, or ANOTHER object on "
                     "the plate) instead of assuming that anything not resting on its own previous "
                     "layer is bridging over air.");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionBool(false));

    // NEOTKO_GRAVITY_TAG s226 — see PrintConfig.hpp: ratio of the layer height, not millimetres.
    def = this->add("gravity_contact_gap_ratio", coFloat);
    def->label = L("Gravity contact tolerance");
    def->tooltip = L("How close a surface must be to what lies underneath to count as resting on it, "
                     "as a fraction of the layer height. The mesh is sliced at one plane per layer, at "
                     "mid-height, so a gap under half a layer cannot be distinguished by the slicer "
                     "anyway. Lower values are stricter (more bridges).");
    def->min = 0.;
    def->max = 1.;
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionFloat(0.5));

    // NeotkoLIBRE — Assembled Boolean mode (per-object). Default true = stock boolean union of
    // the object's parts. Set false from the object context menu (LibreMode) to slice the
    // assembled parts without boolean union (overlaps allowed).
    def = this->add("neotko_assemble_boolean", coBool);
    def->label = L("Assembled boolean union");
    def->tooltip = L("When off, the parts of a multi-part (assembled) object are sliced without "
                     "boolean union, so overlapping parts keep their own perimeters. "
                     "Default on = stock behaviour.");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionBool(true));

    // NEOTKO_MIXEDFIL_SANDWICH_TAG — object-wide "MixedFilament Object" mode (Sandwich
    // Painter gizmo). Set from the gizmo's "MixedFilament Object" checkbox, not from the
    // print settings tab. Default off = stock per-face painted-slot behaviour.
    def = this->add("mixed_filament_sandwich_mode", coBool);
    def->label = L("MixedFilament Object mode");
    def->tooltip = L("When on, every top-surface and penultimate region of this object uses an "
                     "auto-generated sandwich approximating (via TD) the colour of the object's "
                     "assigned MixedFilament, with Perimeter Override forced on. Disables manual "
                     "painting/patterns for this object. Requires the object's extruder to resolve "
                     "to a MixedFilament.");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionBool(false));

    // 4-nov-2026 — MixedFilament Object con receta por PROFUNDIDAD (el Depth recipe de los stickers):
    // capas enteras bajo cada top y sobre cada bottom, hasta `mixed_filament_depth_max` mm, para que la
    // cara iguale el color de la pared. Solo cuenta con mixed_filament_sandwich_mode encendido. Lo
    // escribe el gizmo (Object & TD), sin widget en Tab.cpp.
    def = this->add("mixed_filament_depth_mode", coBool);
    def->label = L("MixedFilament depth recipe");
    def->tooltip = L("Build the top and bottom colour from whole layers under the surface, "
                     "as deep as needed (up to the max depth), so it matches the walls.");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("mixed_filament_depth_max", coFloat);
    def->label = L("MixedFilament max depth");
    def->tooltip = L("The deepest the MixedFilament depth recipe may go.");
    def->sidetext = L("mm");
    def->min = 0.2;
    def->max = 10.;
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionFloat(5.));

    // 5-nov-2026 — zona de la receta por profundidad en CHAFLÁN (a 45°, encoge hacia dentro al bajar, como la
    // pintura de Orca) en vez de recta. Opción para comparar en RealView.
    def = this->add("mixed_filament_depth_chamfer", coBool);
    def->label = L("MixedFilament depth chamfer");
    def->tooltip = L("Shrink the depth zone inwards as it goes deeper (45°), like painted surfaces, instead of a straight column.");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionBool(false));

    // 6-nov-2026 — a qué color apunta la receta (objetivo = la pared del MF): 0 Light mix (franjas promediadas
    // en lineal), 1 Panel swatch (la muestra del panel), 2 RealView (franjas con el Nozzle smear de RealView).
    def = this->add("mixed_filament_depth_model", coInt);
    def->label = L("MixedFilament depth colour model");
    def->tooltip = L("Which colour the depth recipe aims at: 0 light mix, 1 panel swatch, 2 RealView (nozzle smear), 3 Layer model (light inside stacked layers; follows RealView through color_pack.json).");
    def->min = 0;
    def->max = 3;
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionInt(2));

    def = this->add("mixed_filament_depth_smear", coFloat);
    def->label = L("MixedFilament depth nozzle smear");
    def->tooltip = L("Nozzle smear for the RealView colour model, same as RealView's Fused lines.");
    def->sidetext = L("mm");
    def->min = 0;
    def->max = 1;   // min/max son int en ConfigOptionDef: 0.3 se quedaba en 0 y la app no arrancaba; el código ya recorta a 0,3
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionFloat(0.1));

    // "id:mm,id:mm" — máx. de profundidad por MixedFilament (o filamento pintado); vacío = el del objeto.
    def = this->add("mixed_filament_depth_max_per_mf", coString);
    def->label = L("MixedFilament depth max per filament");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionString(""));

    // NEOTKO_HAE_TAG s247 — Height Adaptive Effects curves (docs/FUTURE/HEIGHT_ADAPTIVE_EFFECTS_PLAN.md).
    // Hidden blob keys, same contract as the Sandwich pass stacks and the ALH recolor plan: written
    // per-object by the Height Adaptive Effects gizmo, never shown in any optgroup. Format
    // "z:value[:tension]|…" (Feature/HeightAdaptive/HeightCurve.hpp). Empty = off.
    // NEOTKO_HAE_EXPANSION_TAG — the two XY ones are the undocumented Expansion effect (plan §1).
    def = this->add("neotko_hae_xy_contour", coString);
    def->label = L("Height adaptive XY contour compensation curve");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionString(""));

    def = this->add("neotko_hae_xy_hole", coString);
    def->label = L("Height adaptive XY hole compensation curve");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionString(""));

    def = this->add("neotko_hae_infill_width", coString);
    def->label = L("Height adaptive sparse infill line width curve");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionString(""));

    def = this->add("neotko_hae_fuzzy_thickness", coString);
    def->label = L("Height adaptive fuzzy skin thickness curve");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionString(""));

    // NEOTKO_HAE_TAG s248 — Adaptive Effector level 0 (ADAPTIVE_EFFECTOR_PLAN.md §4): the keys the
    // two existing hooks already resolve per layer. Same hidden blob contract as the four above.
    for (const char *k : { "neotko_hae_outer_wall_width",
                           "neotko_hae_inner_wall_width",
                           "neotko_hae_fuzzy_point_distance",
                           "neotko_hae_fuzzy_scale",
                           "neotko_hae_fuzzy_octaves",
                           "neotko_hae_fuzzy_persistence" }) {
        def = this->add(k, coString);
        def->label = L("Height adaptive effect curve");
        def->mode = comDevelop;
        def->set_default_value(new ConfigOptionString(""));
    }

    // NEOTKO_LIBRE_TAG_START — Feature 3: Bridge Infill Control
    def = this->add("multipass_path_gradient", coBool);
    def->label = L("Path Gradient Blend");
    def->category = L("Quality");
    def->tooltip = L("When enabled together with MultiPass Blend, creates a diagonal color gradient "
                     "within each top surface path by varying Z height and extrusion flow simultaneously. "
                     "Pass 0 ramps Z from layer bottom to top (flow 0→1); Pass 1 stays at nominal Z "
                     "with complementary flow (1→0). Requires MultiPass Blend enabled.");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("path_gradient_segments", coInt);
    def->label = L("Path Gradient Segments");
    def->category = L("Quality");
    def->tooltip = L("Reserved for future path subdivision. Currently unused — gradient uses "
                     "existing polyline points.");
    def->min  = 4;
    def->max  = 256;
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionInt(32));

    def = this->add("path_gradient_min_flow_pct", coInt);
    def->label = L("Path Gradient Min Flow %");
    def->category = L("Quality");
    def->tooltip = L("Minimum flow percentage at the near-zero end of a PathBlend pass. "
                     "Prevents gaps from truly zero extrusion. Range 0-30. Default 5.");
    def->min  = 0;
    def->max  = 30;
    def->sidetext = L("%");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionInt(5));
    // NEOTKO_MULTIPASS_TAG_END

    // NEOTKO_PATHBLEND_TAG_START — MultiPathBlend: independent gradient blend system
    def = this->add("pathblend_num_passes", coInt);
    def->label = L("PathBlend num passes");
    def->category = L("Quality");
    def->tooltip = L("Number of gradient passes (1-4). Each pass maps to a tool; the blend "
                     "is computed automatically from surface_t.");
    def->min  = 1;
    def->max  = 4;
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionInt(2));

    def = this->add("pathblend_tool_1", coInt);
    def->label = L("PathBlend tool 1");
    def->category = L("Quality");
    def->min  = 0;
    def->max  = 15;
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionInt(0));

    def = this->add("pathblend_tool_2", coInt);
    def->label = L("PathBlend tool 2");
    def->category = L("Quality");
    def->min  = 0;
    def->max  = 15;
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionInt(1));

    def = this->add("pathblend_tool_3", coInt);
    def->label = L("PathBlend tool 3");
    def->category = L("Quality");
    def->min  = 0;
    def->max  = 15;
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionInt(2));

    def = this->add("pathblend_tool_4", coInt);
    def->label = L("PathBlend tool 4");
    def->category = L("Quality");
    def->min  = 0;
    def->max  = 15;
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionInt(3));

    // Note: ConfigDef::min/max are int in this fork — do NOT use sub-integer float bounds.
    def = this->add("pathblend_layer_ratio_1", coFloat);
    def->label = L("PathBlend layer ratio 1");
    def->category = L("Quality");
    def->tooltip = L("Layer height ratio for pass 1 at its active extreme (0.05–5.0).");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionFloat(1.0));

    def = this->add("pathblend_layer_ratio_2", coFloat);
    def->label = L("PathBlend layer ratio 2");
    def->category = L("Quality");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionFloat(1.0));

    def = this->add("pathblend_layer_ratio_3", coFloat);
    def->label = L("PathBlend layer ratio 3");
    def->category = L("Quality");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionFloat(1.0));

    def = this->add("pathblend_layer_ratio_4", coFloat);
    def->label = L("PathBlend layer ratio 4");
    def->category = L("Quality");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionFloat(1.0));

    def = this->add("pathblend_min_ratio", coFloat);
    def->label = L("PathBlend min ratio");
    def->category = L("Quality");
    def->tooltip = L("Minimum extrusion ratio for the leading pass at t=0. "
                     "Prevents zero-extrusion gaps. Default 0.05. Range enforced by UI.");
    // No min/max: ConfigDef bounds are int — sub-integer float bounds truncate to 0 and fail validation.
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionFloat(0.05));

    def = this->add("pathblend_max_ratio", coFloat);
    def->label = L("PathBlend max ratio");
    def->category = L("Quality");
    def->tooltip = L("Maximum extrusion ratio cap for the dominant pass at its peak (t=0 for pass 0). "
                     "100% = full extrusion (default). Lower values reduce peak flow; pass 1 fills "
                     "the complement so total flow stays 1.0.");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionFloat(1.0));

    def = this->add("pathblend_ease_mode", coInt);
    def->label = L("PathBlend gradient curve");
    def->category = L("Quality");
    def->tooltip = L("Easing function for the blend gradient. "
                     "0=Linear, 1=Ease In (t²), 2=Ease Out (1-(1-t)²), 3=Ease In/Out (smoothstep).");
    def->min  = 0;
    def->max  = 3;
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionInt(0));

    def = this->add("pathblend_surface", coInt);
    def->label = L("PathBlend surface");
    def->category = L("Quality");
    def->tooltip = L("0 = top + penultimate, 1 = top only, 2 = penultimate only.");
    def->min  = 0;
    def->max  = 2;
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionInt(0));

    // NEOTKO_PATHBLEND_TAG — s58 Fix D: invert_gradient is now a COLOUR-ONLY inverter.
    // Z direction is always ascending (nozzle climbs from bottom_z at Y_min to
    // nominal_z at Y_max) regardless of this flag — prevents drag and collisions.
    // The flag now only controls which pass's tool dominates each side of the
    // gradient (Y_min vs Y_max in the per-surface bounding box).
    def = this->add("pathblend_invert_gradient", coBool);
    def->label = L("Reverse Flow Max to Min (unsafe)");
    def->category = L("Quality");
    def->tooltip = L("Flips which side of the gradient is dominated by which tool.\n"
                     "Does NOT change Z direction — the nozzle always ascends from\n"
                     "bottom_z (Y_min) to nominal_z (Y_max).\n\n"
                     "OFF (default): pass-0 tool's flow ramps from LOW at Y_min to HIGH\n"
                     "at Y_max — both Z and flow ascend along the same axis (safe).\n"
                     "ON: pass-0 tool's flow ramps from HIGH at Y_min to LOW at Y_max.\n\n"
                     "Useful when the gradient direction looks 'backwards' on a\n"
                     "specific object orientation but you don't want to swap the\n"
                     "config tools manually.");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("pathblend_fill_angle", coInt);
    def->label = L("Fill angle override (PathBlend)");
    def->category = L("Quality");
    def->tooltip = L("Fill line direction in degrees for PathBlend surfaces. Default 45.\n"
                     "-1 = auto: follows OrcaSlicer's standard infill rotation, which flips "
                     "90 degrees on every other layer.\n"
                     "This is NOT only a surface-finish setting: PathBlend assigns each printed "
                     "line its ramp height from the Y centroid of that line, so the angle decides "
                     "which lines exist and where their centroids fall - it changes the gradient "
                     "itself. Lines running along Y all share the same centroid and collapse the "
                     "gradient entirely. With -1 the angle flips every other layer, so the effect "
                     "is not the same from one layer to the next.");
    def->min  = -1;
    def->max  = 359;
    def->mode = comDevelop;
    // NEOTKO_PATHBLEND_TAG — s280b: default 45, no -1. Mismo criterio y misma constante
    // que ColorStitch (ver COLORSTITCH_DEFAULT_ANGLE_DEG en PrintConfig.hpp).
    // El tooltip viejo decia "-1 = follow top surface fill angle" y era FALSO: el codigo
    // (Fill.cpp) cae al base_angle alternante, no al angulo del top.
    def->set_default_value(new ConfigOptionInt(COLORSTITCH_DEFAULT_ANGLE_DEG));

    // NEOTKO_PATHBLEND_TAG — s69 miniblob: per-zone PathBlend settings (JSON).
    // Hidden keys, written/read by the PathBlend dialog per zone (Top/Penu),
    // never shown in optgroups.  Empty default → from_region_config() reads the
    // flat pathblend_* keys (back-compat).
    def = this->add("pathblend_top", coString);
    def->label = L("PathBlend settings (Top)");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionString(""));

    def = this->add("pathblend_penu", coString);
    def->label = L("PathBlend settings (Penultimate)");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionString(""));
    // NEOTKO_PATHBLEND_TAG_END

    // NEOTKO_SANDWICH_TAG_START — Sandwich pass-stack blob (serialized JSON).
    // Hidden keys: written/read by the Sandwich dialog, never shown in optgroups.
    def = this->add("neotko_surface_passes_top", coString);
    def->label = L("Sandwich pass stack (Top)");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionString(""));

    def = this->add("neotko_surface_passes_penu", coString);
    def->label = L("Sandwich pass stack (Penultimate)");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionString(""));

    // NEOTKO_SUPPORTZONES_TAG s288 — el GESTO que creó una zona de soporte (JSON serializado).
    //
    // Clave oculta, por VOLUMEN, escrita y leída sólo por GLGizmoSupportZones. Guarda los dos
    // clics y los mandos con los que se construyó el pilar, en espacio del OBJETO, para poder
    // volver a editarlo en vez de tener que borrarlo y repetir el gesto.
    //
    // 🚨 Es puramente descriptiva: el motor NO la lee y NO cambia ni un micrón de lo que se
    // imprime. Lo que cambia la impresión es la malla del volumen, que se invalida sola. Por eso
    // tiene rama propia de "no invalida nada" en PrintObject::invalidate_state_by_config_options().
    //
    // Mismo contrato que los dos blobs de Sandwich de aquí arriba: coString, comDevelop, default
    // vacío, nunca en un optgroup.
    def = this->add("neotko_support_zone_gesture", coString);
    def->label = L("Support zone gesture");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionString(""));

    // NEOTKO_SUPPORTZONES_TAG s299 — el ángulo de la zona, y esta SÍ la lee el motor.
    //
    // 🔑 El ángulo ya viaja dentro del JSON del gesto de aquí arriba, pero el generador de soporte
    // no puede ponerse a parsear JSON: esta clave suelta es la frontera limpia entre el editor y
    // el motor. Las dos se escriben a la vez en write_pillar_into().
    //
    // 🚨 Y por eso, al revés que el gesto, ésta invalida posSupportMaterial: cambiar el ángulo
    // cambia por dónde baja la columna, así que hay que volver a generar el soporte. Ver la rama
    // de PrintObject::invalidate_state_by_config_options().
    //
    // 0 = "usa el ángulo por defecto", igual que el 0 de support_filament en una zona.
    // NEOTKO_SUPPORTZONES_TAG s299c — «sólo bajo el voladizo», por zona.
    //
    // 🔑 Un enforcer clásico dice "soporta TODO lo que caiga dentro de este bloque, como si fuera
    // un voladizo de 90°", en TODAS las capas que el bloque cruza. Para un bloque dibujado a mano
    // eso está bien; para un pilar que sube desde la cama hasta la superficie que quieres sujetar
    // es un desastre: siembra contacto en cada capa por la que pasa, así que salen soportes
    // pegados a la pared del objeto en todo el recorrido. El dueño lo estaba tapando con support
    // blockers, que era la señal de que faltaba esta opción.
    //
    // Con esto encendido, la zona sólo siembra contacto donde la geometría dice que hay superficie
    // sin apoyo — el MISMO criterio 2D entre capas que usa el soporte automático — y en el resto
    // de su altura se limita a ser el corredor por el que baja la columna.
    //
    // 🚨 Sigue sin decidir NADA sobre necesidad de soporte fuera de la zona: acota hacia dentro,
    // nunca hacia fuera. Es un diff 2D entre capas, ni rayos ni normales (§8 del plan).
    def = this->add("neotko_zone_roof_only", coBool);
    def->label = L("Support zone: only under unsupported surface");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionBool(false));

    // NEOTKO_SUPPORTZONES_TAG s299c — «maciza»: el bloque es la columna.
    //
    // 🔑 Su razonamiento, y es el bueno: lo que está antes del codo es la parte BÁSICA (la que
    // aguanta) y lo que viene después es la NECESARIA. La básica no tiene por qué justificarse
    // tocando un voladizo: existe porque hace falta algo debajo. Sin esto, lo que desciende es la
    // sección del contacto y el pilar sale más flaco de lo que se dibujó.
    // NEOTKO_SUPPORTZONES_TAG s299d — «sólo aterriza al final».
    //
    // 🔑 El gesto de una zona dice dos cosas: de dónde cuelga y DÓNDE ATERRIZA. Sólo la segunda es
    // un apoyo querido. Sin esto, la columna se posa sobre cada superficie superior del objeto por
    // la que pasa —en una pieza hueca, cada repisa interior— y genera su interfaz allí, que es lo
    // que se ve en el visor como un parche macizo dentro de la pieza.
    // NEOTKO_SUPPORTZONES_TAG s343e — un SUPPORT_BLOCKER con esto a true es un CORTE: además de
    // quitar semillas (lo que ya hace cualquier bloqueador) se resta de las capas de soporte
    // finales, así que corta también las columnas que bajan desde arriba. Lo escribe el gizmo.
    def = this->add("neotko_support_cut", coBool);
    def->label = L("Support cut");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("neotko_zone_land_only", coBool);
    def->label = L("Support zone: only land at the end");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionBool(false));

    // NEOTKO_SUPPORTZONES_TAG s344f — Choose: la columna baja en PATAS, una por tocón (trípode).
    def = this->add("neotko_zone_legs", coBool);
    def->label = L("Support zone: one leg per stump");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("neotko_zone_solid", coBool);
    def->label = L("Support zone: print the whole block");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("neotko_zone_lean_deg", coFloat);
    def->label = L("Support zone lean angle");
    def->sidetext = L("°");
    def->min = 0;
    def->max = 89;
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionFloat(0.));

    // NEOTKO_ALHCOLOR_TAG — Fase 5.3. Hidden blob key, same contract as the Sandwich pass
    // stacks above: written/erased per-object by the Precision ALH gizmo (opt-in), never
    // shown in optgroups. Consumed by the engine only from Fase 5.4 on.
    def = this->add("neotko_slope_perimeter_recolor", coString);
    def->label = L("Slope perimeter recolor plan");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionString(""));

    // NEOTKO_ALHCOLOR_TAG s240 — los dos toggles del gizmo Precision ALH eran estado de
    // SESIÓN (miembros del gizmo), así que al reabrir un 3mf el objeto volvía con sus
    // alturas pero sin las opciones con las que se generaron → repro inexacto. Se guardan
    // por objeto, como el blob de arriba. Sin widget en Tab.cpp: las escribe el gizmo.
    def = this->add("neotko_alh_adapt_to_color", coBool);
    def->label = L("Precision ALH — adapt to color");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("neotko_alh_slope_recolor", coBool);
    def->label = L("Precision ALH — slope recolor");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionBool(false));
    // NEOTKO_SANDWICH_TAG_END

    // NEOTKO_MULTIPASS_TAG_START — Neotko Neoweaving
    def = this->add("neotko_interlayer_nesting_enabled", coBool);
    def->label = L("Monotonic Interlayer Nesting");
    def->category = L("Quality");
    def->tooltip = L("On odd layers, shifts the Monotonic infill reference point by half a line spacing "
                     "perpendicular to the fill direction. Lines of layer N fall into the gaps of layer N-1, "
                     "creating XY mechanical interlock. Combine with Neoweaving Linear for XY+Z nesting.");
    // NEOTKO_COLORSTITCH_TAG — s230: oculto salvo modo Develop (decisión usuario). Es un
    // knob de investigación mecánica, no una opción de uso diario; ensuciaba la página
    // Quality junto a los otros dos gates Monotonic.
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionBool(false));

    // NEOTKO_NEOWEAVING_TAG — angle-lock keys consumed by Fill (_infill_direction).
    // The full wave engine + numeric keys (amplitude/period/...) land with GCode/ColorStitch.
    def = this->add("interlayer_neoweave_enabled", coBool);
    def->label = L("Enable Neotko Neoweaving");
    def->category = L("Quality");
    def->tooltip = L("Oscillates the nozzle in Z while printing top surface infill lines, creating an "
                     "interlaced pattern that mechanically bonds adjacent passes.\n\n"
                     "NOTE: Requires a printer with a fast Z axis (CoreXZ, CoreXZY, or equivalent).");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("interlayer_neoweave_mode", coEnum);
    def->label = L("Neoweave mode");
    def->category = L("Quality");
    def->tooltip = L("Wave: continuous triangular-wave Z oscillation along the entire path.\n\n"
                     "Linear: each individual line ramps linearly from -amplitude to +amplitude "
                     "(alternating direction per line).");
    def->enum_keys_map = &ConfigOptionEnum<NeoweaveMode>::get_enum_values();
    def->enum_values.push_back("wave");
    def->enum_values.push_back("linear");
    def->enum_labels.push_back(L("Wave (continuous)"));
    def->enum_labels.push_back(L("Linear (per-line ramp)"));
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionEnum<NeoweaveMode>(NeoweaveMode::Wave));

    def = this->add("neoweave_filter", coEnum);
    def->label = L("Solid infill filter");
    def->category = L("Quality");
    def->tooltip = L("Controls which solid infill types are affected by surface neoweaving.\n\n"
                     "Top only: Only top surface layers (stTop + penultimate) — recommended.\n\n"
                     "All: All solid infill types — legacy behavior.");
    def->enum_keys_map = &ConfigOptionEnum<NeoweaveFilter>::get_enum_values();
    def->enum_values.push_back("all");       // index 0 = NeoweaveFilter::All
    def->enum_values.push_back("top_only");  // index 1 = NeoweaveFilter::TopOnly
    def->enum_labels.push_back(L("All solid infill"));
    def->enum_labels.push_back(L("Top only (recommended)"));
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionEnum<NeoweaveFilter>(NeoweaveFilter::TopOnly));

    // NEOTKO_NEOWEAVING_PORT_TAG — WAVESUPPORT_PLAN.md Fase 1: numeric keys ported from
    // FULLSPECTRUM095 PrintConfig.cpp verbatim (labels/tooltips/ranges/defaults unchanged).
    def = this->add("interlayer_neoweave_min_length", coFloat);
    def->label = L("Minimum line length for linear neoweave");
    def->category = L("Quality");
    def->tooltip = L("Linear neoweave mode only. Lines shorter than this are printed at nominal Z without ramp.");
    def->sidetext = "mm";
    def->min = 0;
    def->max = 50.0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(3.0));

    def = this->add("interlayer_neoweave_amplitude", coFloat);
    def->label = L("Neoweave Z amplitude");
    def->category = L("Quality");
    def->tooltip = L("Peak Z deviation during oscillation. Typical: 0.05-0.2 mm.");
    def->sidetext = "mm";
    def->min = 0.01;
    def->max = 2.0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.1));

    def = this->add("interlayer_neoweave_period", coFloat);
    def->label = L("Neoweave oscillation period");
    def->category = L("Quality");
    def->tooltip = L("Distance for one complete Z oscillation cycle. 0 = auto (line width).");
    def->sidetext = "mm";
    def->min = 0;
    def->max = 20.0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.));

    def = this->add("interlayer_neoweave_max_z_speed", coFloat);
    def->label = L("Neoweave max Z speed");
    def->category = L("Quality");
    def->tooltip = L("Maximum Z axis speed during neoweaving. XY speed is capped to stay within this limit.");
    def->sidetext = "mm/s";
    def->min = 1;
    def->max = 100;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(20.));

    def = this->add("neoweave_penultimate_layers", coInt);
    def->label = L("Neoweave penultimate layers");
    def->category = L("Quality");
    def->tooltip = L("Number of penultimate layers that receive neoweaving. "
                     "0 = disabled (only top surface is neoweaved). "
                     "1+ = that many penultimate layers also get Z-motion treatment.");
    def->min = 0;
    def->max = 10;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(1));

    def = this->add("neoweave_speed_pct", coInt);
    def->label = L("Neoweave speed %");
    def->category = L("Quality");
    def->tooltip = L("Speed multiplier for neoweaved lines (Linear mode). "
                     "100 = no change. Lower values improve Z precision on narrow lines. "
                     "Applied to the G1 Z move; firmware inherits this speed for the following extrusion.");
    def->sidetext = "%";
    def->min = 1;
    def->max = 200;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(100));

    def = this->add("infill_neoweave_enabled", coEnum);
    def->label = L("Infill Neoweaving");
    def->category = L("Strength");
    def->tooltip = L("Per-object override for infill neoweaving.\n\n"
                     "Inherit: use global preset setting.\n"
                     "Enable: force-enable for this object.\n"
                     "Disable: force-disable for this object.");
    def->enum_keys_map = &ConfigOptionEnum<InfillNeoweaveOverride>::get_enum_values();
    def->enum_values.push_back("inherit");
    def->enum_values.push_back("enable");
    def->enum_values.push_back("disable");
    def->enum_labels.push_back(L("Inherit from preset"));
    def->enum_labels.push_back(L("Enable"));
    def->enum_labels.push_back(L("Disable"));
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionEnum<InfillNeoweaveOverride>(InfillNeoweaveOverride::Inherit));

    def = this->add("infill_neoweave_amplitude", coFloat);
    def->label = L("Infill neoweave Z amplitude");
    def->category = L("Strength");
    def->tooltip = L("Peak Z deviation during infill oscillation. Typical: 0.05-0.3 mm.");
    def->sidetext = "mm";
    def->min = 0.01;
    def->max = 2.0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.1));

    def = this->add("infill_neoweave_period", coFloat);
    def->label = L("Infill neoweave oscillation period");
    def->category = L("Strength");
    def->tooltip = L("Distance for one complete Z oscillation cycle in infill. 0 = auto (line width).");
    def->sidetext = "mm";
    def->min = 0;
    def->max = 20.0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.));

    def = this->add("infill_neoweave_max_z_speed", coFloat);
    def->label = L("Infill neoweave max Z speed");
    def->category = L("Strength");
    def->tooltip = L("Maximum Z speed during infill neoweaving. XY sparse infill speed is capped accordingly.");
    def->sidetext = "mm/s";
    def->min = 1;
    def->max = 100;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(20.));
    // NEOTKO_NEOWEAVING_TAG_END

    // NEOTKO_NEOTOWER_TAG_START — NeoTower post-slice wipe tower planner
    def = this->add("interlayer_colormix_enabled", coBool);
    def->label = L("Enable Surface ColorStitch"); // NEOTKO_COLORSTITCH_TAG
    def->category = L("Quality");
    def->tooltip = L("Distributes top and/or penultimate surface lines across multiple extruders "
                     "to create a mixed-color effect. Requires a multi-material setup (2-4 extruders).");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("interlayer_colormix_surface", coInt);
    def->label = L("Surface effects");
    def->category = L("Quality");
    def->tooltip = L("0 = Both (top + penultimate layers)\n1 = Top surface only\n2 = Penultimate layers only");
    def->min = 0;
    def->max = 2;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(0));

    // NEOTKO_COLORSTITCH_TAG — s58 line distribution mode.
    // Controls slot-to-line mapping for ColorStitch and PathBlend (Top + Penultimate).
    def = this->add("surface_color_mix_lane_mode", coInt);
    def->label = L("Line distribution mode");
    def->category = L("Quality");
    def->tooltip = L("How pattern slots are mapped to extrusion lines.\n"
                     "0 = Default — slot = line_index % n_slots (legacy, safest)\n"
                     "1 = GeoSort — sort lines by position perpendicular to fill direction\n"
                     "2 = LaneQuant — quantize each line to a 'lane' so fragmented stripes "
                     "stay the same colour (most geometric)\n"
                     "3 = DirCluster — cluster lines by direction first, then LaneQuant per "
                     "cluster (handles sub-regions where the fill engine rotated direction)");
    def->min = 0;
    def->max = 3;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(0));

    // NEOTKO_COLORSTITCH_TAG — Monotonic Line replan: how the contour connector handles the
    // self-loop case (cp_start == cp_end) in FillBase.cpp take_limited(). On acute corners,
    // adjacent Monotonic scanlines snap to the same T-joint and the legacy anchor returns onto
    // the infill line, leaving half a line-width of overlap that accumulates layer over layer.
    // Test gate for three candidate fixes (0 = legacy, unchanged everywhere else).
    def = this->add("colorstitch_monotonic_replan", coInt);
    def->label = L("Monotonic Line Replan");
    def->category = L("Quality");
    def->tooltip = L("Anchor strategy for the contour connector self-loop at acute corners "
                     "(Monotonic Line micro-accumulation).\n"
                     "0 = Default — legacy clearance (length - line_half_width)\n"
                     "1 = Full clearance — keep a whole line width of gap (length - 2*half_width)\n"
                     "2 = Veto self-loop — drop the contour anchor entirely when start == end\n"
                     "3 = Local budget — ignore the global length clamp, rely only on the "
                     "per-side untaken-length budget");
    def->min = 0;
    def->max = 3;
    // NEOTKO_COLORSTITCH_TAG — s230: oculto salvo modo Develop (decisión usuario). Sigue
    // siendo un gate de test entre 4 estrategias de anclaje, no una opción de usuario.
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionInt(0));

    // NEOTKO_COLORSTITCH_TAG — ColorStitch on the continuous Monotonic pattern.
    // FillMonotonic fuses adjacent scanlines into one continuous ExtrusionPath via perimeter
    // connectors (unlike Monotonic Line, which keeps lines separate). When ON, ColorStitch splits
    // each fused path into per-colour runs so every visual line carries its assigned tool; the
    // connector arc at a colour boundary stays with the OUTGOING colour. Done entirely post-hoc in
    // ColorStitch — standard (non-ColorStitch) Monotonic infill is NOT affected.
    // s230 — DEJA DE SER OPCIÓN: siempre activa (default true, retirada de la UI del Tab y
    // forzada a true en el motor, ver ColorStitch.cpp). Con esto ColorStitch funciona de
    // serie sobre Monotonic continuo, Rectilinear e Hilbert Curve, y también sobre Concentric /
    // Octogram / Archimedean (ahí la distribución no siempre es uniforme, pero da efectos
    // válidos). La key se conserva para no romper la lectura de 3mf antiguos.
    def = this->add("colorstitch_monotonic_split", coBool);
    def->label = L("ColorStitch on Monotonic (continuous)");
    def->category = L("Quality");
    def->tooltip = L("Make ColorStitch work on the continuous Monotonic pattern (not just Monotonic "
                     "Line). Splits each fused continuous path into per-colour runs — every visual "
                     "line keeps its own tool, continuity is preserved within a same-colour run, and "
                     "the connector arc at a colour change is kept with the outgoing colour.\n\n"
                     "Only affects surfaces where a ColorStitch profile is active; ordinary Monotonic "
                     "infill is untouched.");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionBool(true));

    def = this->add("interlayer_colormix_tool_a", coInt);
    def->label = L("First tool (A)");
    def->category = L("Quality");
    def->tooltip = L("First extruder in the mixing cycle (T0-T3, 0-based).");
    def->sidetext = L("T0-T3");
    def->min = 0;
    def->max = 3;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(0));

    def = this->add("interlayer_colormix_tool_b", coInt);
    def->label = L("Second tool (B)");
    def->category = L("Quality");
    def->tooltip = L("Second extruder in the mixing cycle (T0-T3).");
    def->sidetext = L("T0-T3");
    def->min = 0;
    def->max = 3;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(1));

    def = this->add("interlayer_colormix_tool_c", coInt);
    def->label = L("Third tool (C, -1 = off)");
    def->category = L("Quality");
    def->tooltip = L("Third extruder. Set to -1 to use only two tools.");
    def->sidetext = L("T0-T3 or -1");
    def->min = -1;
    def->max = 3;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(-1));

    def = this->add("interlayer_colormix_tool_d", coInt);
    def->label = L("Fourth tool (D, -1 = off)");
    def->category = L("Quality");
    def->tooltip = L("Fourth extruder. Set to -1 to use only two or three tools.");
    def->sidetext = L("T0-T3 or -1");
    def->min = -1;
    def->max = 3;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(-1));

    def = this->add("interlayer_colormix_min_length", coFloat);
    def->label = L("Minimum line length (ColorStitch)"); // NEOTKO_COLORSTITCH_TAG
    def->category = L("Quality");
    def->tooltip = L("ColorStitch skips lines shorter than this value — they are printed with the "
                     "region's default extruder instead of being split by tool.\n"
                     "Higher values = fewer tool changes but more uncoloured gaps.\n"
                     "Set to 0 to colour every line regardless of length.");
    def->sidetext = "mm";
    def->min = 0;
    def->max = 50.0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.5)); // s348 — 0.5: con 3 mm (valor de muchos presets) las piezas pequeñas de stickers/letras quedaban sin repartir

    def = this->add("interlayer_colormix_pattern_top", coString);
    def->label = L("Top surface pattern");
    def->category = L("Quality");
    def->tooltip = L("Tool sequence for top surface lines. Digits 1-4 (1=T0, 2=T1, 3=T2, 4=T3).\n"
                     "Examples: \"12\" = alternate T0/T1, \"1221\" = T0,T1,T1,T0 then repeat.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionString("12"));

    def = this->add("interlayer_colormix_pattern_penultimate", coString);
    def->label = L("Penultimate layer pattern");
    def->category = L("Quality");
    def->tooltip = L("Tool sequence for penultimate layer lines. Same format as top surface pattern.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionString("12"));

    // NEOTKO_COLORSTITCH_TAG — s60 numeric gradient mode (Step 1 of UX plan).
    // 0 = Legacy pattern string (interlayer_colormix_pattern_top/_penultimate)
    // 1 = Linear 2-color dithered gradient (tool_a + tool_b, percent split)
    //     The dither is generated per-surface at slice time, sized to match
    //     the actual line count of that surface — small surfaces get fewer
    //     lines proportionally, large surfaces get a finer gradient. Uses a
    //     Bresenham-style error-diffusion to spread tool B amongst tool A so
    //     there is no hard band transition. Future modes (2=Linear3, 3=Custom
    //     bands) will be added in subsequent steps.
    def = this->add("interlayer_colormix_mode", coInt);
    def->label = L("Pattern mode");
    def->category = L("Quality");
    def->tooltip = L("How the per-line tool sequence is built.\n"
                     "0 = Pattern string (legacy: use the Top/Penultimate string fields).\n"
                     "1 = Linear 2-color dithered (tool_a + tool_b at pct_a%).\n"
                     "2 = Linear 3-color dithered (tool_a + tool_b + tool_c at pct_a%/pct_b%).\n"
                     "3 = Custom bands (band_count_a/b/c/d — explicit hard band counts).\n"
                     "4 = Custom bands in MM (band_mm_a/b/c/d — the design is defined in\n"
                     "    millimetres over the surface and each extrusion line samples it,\n"
                     "    so the result is independent of line width, of how many lines the\n"
                     "    surface has, and of holes/embossing splitting those lines).");
    def->min = 0;
    def->max = 4;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(0));

    def = this->add("interlayer_colormix_pct_a", coInt);
    def->label = L("Tool A percent");
    def->category = L("Quality");
    def->tooltip = L("Percent of lines assigned to Tool A (0-100).\n"
                     "Linear 2-color: Tool B receives the remaining 100 - pct_a percent.\n"
                     "Linear 3-color: Tool A receives pct_a; Tool B receives pct_b; Tool C receives 100-pct_a-pct_b.");
    def->sidetext = "%";
    def->min = 0;
    def->max = 100;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(50));

    def = this->add("interlayer_colormix_pct_b", coInt);
    def->label = L("Tool B percent (Linear 3-color)");
    def->category = L("Quality");
    def->tooltip = L("Percent of lines assigned to Tool B in Linear 3-color mode (0-100).\n"
                     "Tool C receives 100 - pct_a - pct_b. The dialog clamps pct_b so that\n"
                     "pct_a + pct_b <= 100.");
    def->sidetext = "%";
    def->min = 0;
    def->max = 100;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(33));

    def = this->add("interlayer_colormix_easing", coInt);
    def->label = L("Gradient easing");
    def->category = L("Quality");
    def->tooltip = L("Shape of the dither probability curve across the surface.\n"
                     "0 = Linear (constant ratio across the gradient)\n"
                     "1 = Ease-In (slow start, dense Tool B at the end)\n"
                     "2 = Ease-Out (fast start, dense Tool B at the beginning)\n"
                     "3 = Ease-In-Out (smoothstep — symmetric, soft on both ends)\n"
                     "4 = Gamma (use the gamma value below)\n"
                     "5 = Hard band (no dither — A then B in clean blocks)");
    def->min = 0;
    def->max = 5;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(0));

    def = this->add("interlayer_colormix_gamma", coFloat);
    def->label = L("Gradient gamma");
    def->category = L("Quality");
    def->tooltip = L("Gamma exponent for the easing curve (only used when Easing = 4).\n"
                     "γ = 1.0 equals Linear. γ > 1 biases the gradient toward Tool A.\n"
                     "γ < 1 biases toward Tool B.");
    def->min = 0.1;
    def->max = 10.0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(1.0));

    // NEOTKO_COLORSTITCH_TAG — s60: invert gradient direction.
    // Reverses the per-line tool sequence after dither/band generation. Useful
    // when the slicer's natural fill order on a given object goes the wrong
    // way visually relative to what the user expects — toggling this saves the
    // hassle of swapping tool slots or pct values manually.
    def = this->add("interlayer_colormix_invert", coBool);
    def->label = L("Invert gradient direction");
    def->category = L("Quality");
    def->tooltip = L("Reverses the order of the generated dither / band sequence.\n"
                     "Use this when the lower layer's natural fill direction makes the\n"
                     "gradient look mirrored — flipping this checkbox is faster than\n"
                     "swapping Color 1 / Color 2 manually.\n"
                     "Has no effect in Pattern-string mode (mode 0).");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    // NEOTKO_COLORSTITCH_TAG — s60: how much the colour zones overlap.
    // Default triangular weights (0.5) give hard 3-zone bands. Wider overlap
    // (closer to 1.0) lets each colour sprinkle into the neighbouring zones,
    // producing the smooth dithered look users expect from a "gradient".
    def = this->add("interlayer_colormix_overlap", coFloat);
    def->label = L("Color overlap");
    def->category = L("Quality");
    def->tooltip = L("How much each colour bleeds into its neighbour's zone in Linear modes.\n"
                     "0.0 = hard zones (sharp band transitions)\n"
                     "1.0 = strong overlap (every colour sprinkles throughout the gradient)\n"
                     "Default 0.6 keeps the gradient direction visible while softening the\n"
                     "transitions so they don't look like 3 hard bands.");
    def->min = 0.0;
    def->max = 1.0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.6));

    def = this->add("interlayer_colormix_min_surface_lines", coInt);
    def->label = L("Min surface lines");
    def->category = L("Quality");
    def->tooltip = L("Surfaces with fewer than this many lines fall back to a single tool "
                     "(Tool A) instead of attempting a gradient. Prevents tiny tops from "
                     "showing a degenerate 1-of-3 split. Set to 0 to never fall back.");
    def->min = 0;
    def->max = 100;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(3));

    // NEOTKO_COLORSTITCH_TAG — s80: repeat the gradient N times across the surface.
    // 1 = single sweep (legacy). N>1 builds the gradient over a 1/N slice of the
    // lines and tiles it N times → N identical repeated gradients. Surface
    // analysis (line count, lane mode) is unchanged.
    def = this->add("interlayer_colormix_repetitions", coInt);
    def->label = L("Gradient repetitions");
    def->category = L("Quality");
    def->tooltip = L("How many times the gradient repeats across the surface.\n"
                     "1 = a single A→B sweep (default).\n"
                     "N = the same gradient repeated N times (e.g. a 1→2 gradient\n"
                     "with repetitions=3 prints three back-to-back 1→2 gradients).");
    def->min = 1;
    def->max = 50;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(1));

    def = this->add("interlayer_colormix_band_count_a", coInt);
    def->label = L("Custom band — count A");
    def->category = L("Quality");
    def->tooltip = L("Number of consecutive lines assigned to Tool A in a custom-bands cycle.\n"
                     "Only used when Pattern mode = 3 (Custom bands).");
    def->min = 0;
    def->max = 200;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(10));

    def = this->add("interlayer_colormix_band_count_b", coInt);
    def->label = L("Custom band — count B");
    def->category = L("Quality");
    def->tooltip = L("Number of consecutive lines assigned to Tool B in a custom-bands cycle.\n"
                     "Set to 0 to skip this tool.");
    def->min = 0;
    def->max = 200;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(10));

    def = this->add("interlayer_colormix_band_count_c", coInt);
    def->label = L("Custom band — count C");
    def->category = L("Quality");
    def->tooltip = L("Number of consecutive lines assigned to Tool C in a custom-bands cycle.\n"
                     "Set to 0 to skip this tool.");
    def->min = 0;
    def->max = 200;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(0));

    def = this->add("interlayer_colormix_band_count_d", coInt);
    def->label = L("Custom band — count D");
    def->category = L("Quality");
    def->tooltip = L("Number of consecutive lines assigned to Tool D in a custom-bands cycle.\n"
                     "Set to 0 to skip this tool.");
    def->min = 0;
    def->max = 200;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(0));

    // NEOTKO_COLORSTITCH_TAG_START — s314: bandas en MILÍMETROS (Pattern mode 4).
    // El "modo campo": el diseño se define en mm sobre la superficie y cada línea
    // extruida PREGUNTA de qué color es el sitio donde cae, en vez de que el motor
    // reparta un recuento de líneas. Ver la nota grande de band_mm_slot_of_proj()
    // en ColorStitch.hpp para el porqué (los tres factores que hacían que un
    // recuento de líneas NO fuera una medida física: ancho por objeto, spacing vs
    // width, y la fragmentación de la superficie).
    // Sólo se leen cuando Pattern mode = 4; un 3mf anterior no las trae y recibe
    // estos defaults sin que nada cambie, porque su `mode` sigue siendo 0..3.
    auto add_band_mm = [this](const char* k, double def_v, const char* lbl, const char* tip) {
        ConfigOptionDef* d = this->add(k, coFloat);
        d->label = L(lbl);
        d->category = L("Quality");
        d->tooltip = L(tip);
        d->sidetext = L("mm");
        d->min = 0; d->max = 1000; d->mode = comAdvanced;
        d->set_default_value(new ConfigOptionFloat(def_v));
    };
    add_band_mm("interlayer_colormix_band_mm_a", 8.0,
                "Custom band — width A (mm)",
                "Physical width of Tool A's band, in millimetres, measured across the "
                "surface perpendicular to the fill lines.\n"
                "Only used when Pattern mode = 4 (Custom bands in mm). The printed band "
                "is snapped to a whole number of extrusion lines, so the value you get "
                "is the nearest multiple of the line spacing.\n"
                "Set to 0 to skip this tool.");
    add_band_mm("interlayer_colormix_band_mm_b", 8.0,
                "Custom band — width B (mm)",
                "Physical width of Tool B's band in millimetres. 0 skips this tool.");
    add_band_mm("interlayer_colormix_band_mm_c", 0.0,
                "Custom band — width C (mm)",
                "Physical width of Tool C's band in millimetres. 0 skips this tool.");
    add_band_mm("interlayer_colormix_band_mm_d", 0.0,
                "Custom band — width D (mm)",
                "Physical width of Tool D's band in millimetres. 0 skips this tool.");
    // NEOTKO_COLORSTITCH_TAG_END — s314

    // NEOTKO_COLORSTITCH_TAG_START — s315: escala del DEGRADADO (modos 1 y 2).
    // Un solo float con tres estados, para no meter dos entradas más en el desplegable de
    // estilos ni cambiar el significado de `mode`:
    //   < 0  (default) → LEGACY. Ruta intacta: dither por índice + surface_color_mix_lane_mode.
    //                    Un 3mf anterior no trae esta clave, recibe -1, y sale byte a byte igual.
    //   == 0           → CAMPO, ajustado a la superficie. El degradado sigue recorriendo la
    //                    pieza entera, pero el dither se evalúa en la posición REAL de cada
    //                    línea. Arregla la distorsión sin cambiar el tamaño del efecto.
    //   > 0            → CAMPO con PERIODO FÍSICO en mm: el degradado se repite cada N mm,
    //                    mida lo que mida la superficie. Deja obsoleto a `repetitions`, que
    //                    reparte un recuento de líneas en vez de una medida.
    // El porqué de los dos estados de campo está en compute_field_groups() (ColorStitch.hpp).
    auto add_grad_span = [this](const char* k, const char* lbl, const char* tip) {
        ConfigOptionDef* d = this->add(k, coFloat);
        d->label = L(lbl);
        d->category = L("Quality");
        d->tooltip = L(tip);
        d->sidetext = L("mm");
        d->min = -1; d->max = 1000; d->mode = comAdvanced;
        // 🔒 s316 fase B: default 0 (campo). Con −1 cualquier 3mf anterior a s315 entraba en
        // legacy sin que nadie lo pidiera. El mínimo sigue en −1 sólo para poder LEER ficheros
        // viejos; handle_legacy_composite los sube a 0.
        d->set_default_value(new ConfigOptionFloat(0.0));
    };
    add_grad_span("interlayer_colormix_gradient_span_mm",
                  "Gradient scale",
                  "How the smooth-blend gradient is laid out.\n"
                  "-1 = Legacy — distribute by line index, honouring \"Line distribution mode\".\n"
                  "0  = Fit to surface — the gradient spans the whole surface, but each line is "
                  "coloured by its real position, so a hole or embossed text no longer squeezes "
                  "the ramp.\n"
                  "> 0 = Repeat every N millimetres — the gradient has a real physical size and "
                  "measures the same on every object, whatever its line width or extent.");
    add_grad_span("interlayer_colormix_penu_gradient_span_mm",
                  "Gradient scale (Penultimate)",
                  "Penultimate-surface variant of the gradient scale.");
    // NEOTKO_COLORSTITCH_TAG_END — s315

    // NEOTKO_COLORSTITCH_TAG — s61: per-role gradient configs.
    // 16 mirror keys with `penu_` infix that override the (top-role) keys
    // above when the slicer is processing a Penultimate surface. Defaults
    // match the top defaults so out-of-the-box behaviour is unchanged for
    // anyone who only ever edited via the Top dialog. The Penultimate
    // dialog edits these directly; ColorStitch and ToolOrdering pick
    // the prefix based on `first_path->role()` at slice time.
    auto add_penu_int = [this](const char* k, int def_v, int mn, int mx,
                                const char* lbl, const char* tip) {
        ConfigOptionDef* d = this->add(k, coInt);
        d->label = L(lbl);
        d->category = L("Quality");
        d->tooltip = L(tip);
        d->min = mn; d->max = mx; d->mode = comAdvanced;
        d->set_default_value(new ConfigOptionInt(def_v));
    };
    auto add_penu_float = [this](const char* k, double def_v, double mn, double mx,
                                  const char* lbl, const char* tip) {
        ConfigOptionDef* d = this->add(k, coFloat);
        d->label = L(lbl);
        d->category = L("Quality");
        d->tooltip = L(tip);
        d->min = mn; d->max = mx; d->mode = comAdvanced;
        d->set_default_value(new ConfigOptionFloat(def_v));
    };
    auto add_penu_bool = [this](const char* k, bool def_v,
                                 const char* lbl, const char* tip) {
        ConfigOptionDef* d = this->add(k, coBool);
        d->label = L(lbl);
        d->category = L("Quality");
        d->tooltip = L(tip);
        d->mode = comAdvanced;
        d->set_default_value(new ConfigOptionBool(def_v));
    };
    add_penu_int  ("interlayer_colormix_penu_mode",          0,  0,   3,
                   "Pattern mode (Penultimate)",
                   "Pattern mode used for Penultimate surfaces. Same encoding as the "
                   "top variant (0=string, 1=Linear2, 2=Linear3, 3=Custom bands).");
    add_penu_int  ("interlayer_colormix_penu_pct_a",         50, 0,  100,
                   "Tool A percent (Penultimate)",
                   "Penultimate-surface variant of Tool A percent.");
    add_penu_int  ("interlayer_colormix_penu_pct_b",         33, 0,  100,
                   "Tool B percent (Penultimate)",
                   "Penultimate-surface variant of Tool B percent.");
    add_penu_int  ("interlayer_colormix_penu_easing",        0,  0,   5,
                   "Gradient easing (Penultimate)",
                   "Penultimate-surface variant of the easing curve.");
    add_penu_float("interlayer_colormix_penu_gamma",         1.0, 0.1, 10.0,
                   "Gradient gamma (Penultimate)",
                   "Penultimate-surface variant of gamma (used when easing = 4).");
    add_penu_int  ("interlayer_colormix_penu_min_surface_lines", 3, 0, 100,
                   "Min surface lines (Penultimate)",
                   "Penultimate-surface variant of the min-lines fallback.");
    add_penu_float("interlayer_colormix_penu_overlap",       0.6, 0.0, 1.0,
                   "Color overlap (Penultimate)",
                   "Penultimate-surface variant of the colour overlap.");
    add_penu_bool ("interlayer_colormix_penu_invert",        false,
                   "Invert gradient direction (Penultimate)",
                   "Penultimate-surface variant of the invert flag.");
    add_penu_int  ("interlayer_colormix_penu_repetitions", 1, 1, 50,
                   "Gradient repetitions (Penultimate)",
                   "Penultimate-surface variant of gradient repetitions.");
    add_penu_int  ("interlayer_colormix_penu_band_count_a", 10, 0, 200,
                   "Custom band — count A (Penultimate)",
                   "Penultimate-surface variant of Custom band A count.");
    add_penu_int  ("interlayer_colormix_penu_band_count_b", 10, 0, 200,
                   "Custom band — count B (Penultimate)",
                   "Penultimate-surface variant of Custom band B count.");
    add_penu_int  ("interlayer_colormix_penu_band_count_c",  0, 0, 200,
                   "Custom band — count C (Penultimate)",
                   "Penultimate-surface variant of Custom band C count.");
    add_penu_int  ("interlayer_colormix_penu_band_count_d",  0, 0, 200,
                   "Custom band — count D (Penultimate)",
                   "Penultimate-surface variant of Custom band D count.");
    // NEOTKO_COLORSTITCH_TAG — s314: variantes penu de las bandas en mm (Pattern mode 4).
    // Mismos defaults que el rol Top: un perfil que nunca abrió el diálogo Penultimate
    // se comporta igual en las dos zonas, que es justo lo que hace falta para que el
    // Top y el Penu compartan diseño por construcción (ver la nota del ancla).
    add_penu_float("interlayer_colormix_penu_band_mm_a", 8.0, 0.0, 1000.0,
                   "Custom band — width A mm (Penultimate)",
                   "Penultimate-surface variant of Custom band A width in mm.");
    add_penu_float("interlayer_colormix_penu_band_mm_b", 8.0, 0.0, 1000.0,
                   "Custom band — width B mm (Penultimate)",
                   "Penultimate-surface variant of Custom band B width in mm.");
    add_penu_float("interlayer_colormix_penu_band_mm_c", 0.0, 0.0, 1000.0,
                   "Custom band — width C mm (Penultimate)",
                   "Penultimate-surface variant of Custom band C width in mm.");
    add_penu_float("interlayer_colormix_penu_band_mm_d", 0.0, 0.0, 1000.0,
                   "Custom band — width D mm (Penultimate)",
                   "Penultimate-surface variant of Custom band D width in mm.");
    add_penu_int  ("interlayer_colormix_penu_tool_a", 0, -1, 3,
                   "First tool (A, Penultimate)",
                   "Penultimate-surface variant of First tool (A).");
    add_penu_int  ("interlayer_colormix_penu_tool_b", 1, -1, 3,
                   "Second tool (B, Penultimate)",
                   "Penultimate-surface variant of Second tool (B).");
    add_penu_int  ("interlayer_colormix_penu_tool_c", 2, -1, 3,
                   "Third tool (C, Penultimate)",
                   "Penultimate-surface variant of Third tool (C). Defaults to 2 (was -1=off).");
    add_penu_int  ("interlayer_colormix_penu_tool_d", 3, -1, 3,
                   "Fourth tool (D, Penultimate)",
                   "Penultimate-surface variant of Fourth tool (D). Defaults to 3 (was -1=off).");

    def = this->add("interlayer_colormix_top_zone", coInt);
    def->label = L("Top surface zone");
    def->category = L("Quality");
    def->tooltip = L("Which top surfaces receive the effect.\n"
                     "0 = All top surfaces (any layer where a top surface exists).\n"
                     "1 = Topmost only (highest Z top surface of the object).");
    def->min  = 0;
    def->max  = 1;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(0));

    def = this->add("interlayer_colormix_penu_zone", coInt);
    def->label = L("Penultimate surface zone");
    def->category = L("Quality");
    def->tooltip = L("Which penultimate surfaces receive the effect.\n"
                     "0 = All penultimate surfaces.\n"
                     "1 = Topmost penultimate only (immediately below the topmost top layer).");
    def->min  = 0;
    def->max  = 1;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(0));

    def = this->add("interlayer_colormix_filament_filter", coInt);
    def->label = L("Filament filter");
    def->category = L("Quality");
    def->tooltip = L("Restrict the effect to regions whose base extruder matches this filament.\n"
                     "0 = apply to all filaments (no filter).\n"
                     "N = apply only when the region solid-infill extruder is filament N (1-indexed).\n"
                     "Useful in Assembled multi-material objects to target specific colour regions.");
    def->min  = 0;
    def->max  = 16;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(0));

    def = this->add("interlayer_colormix_use_virtual", coBool);
    def->label = L("Use virtual (mixed) filaments");
    def->category = L("Quality");
    def->tooltip = L("Enables pattern digits 5-9 to reference Mixed Filament virtual colors. "
                     "When off, only physical tools 1-4 are recognised in the pattern string.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(true));

    def = this->add("interlayer_colormix_angle", coInt);
    def->label = L("Infill angle override");
    def->category = L("Quality");
    def->tooltip = L("Fill line direction on layers where ColorStitch is active.\n"
                     "0 to 359 = the stripes keep this angle on every layer, and the "
                     "3D preview matches the sliced result exactly.\n"
                     "-1 = auto: follow OrcaSlicer's standard infill rotation, which "
                     "alternates by 90 degrees on every other layer. The stripes then "
                     "change direction WITHIN a single ColorStitch band, so no single "
                     "angle can be previewed - the painter marks those bands by "
                     "blinking between the two directions.");
    def->min = -1;
    def->max = 359;
    def->mode = comAdvanced;
    // NEOTKO_COLORSTITCH_TAG — default 45, NOT -1 (auto). See COLORSTITCH_DEFAULT_ANGLE_DEG
    // in PrintConfig.hpp for the why. -1 stays available as a deliberate opt-in.
    def->set_default_value(new ConfigOptionInt(COLORSTITCH_DEFAULT_ANGLE_DEG));

    add_penu_int  ("interlayer_colormix_penu_angle", -1, -1, 359,
                   "Infill angle override (Penultimate)",
                   "Penultimate-surface variant of Infill angle override.");
    // NEOTKO_COLORSTITCH_TAG_END

    // NEOTKO_MULTIPASS_TAG_START — MultiPass Blend
    def = this->add("multipass_enabled", coBool);
    def->label = L("Enable MultiPass Blend");
    def->category = L("Quality");
    def->tooltip = L("Re-prints the top/penultimate surface N times with different tools "
                     "and reduced line width, creating a physical color blend.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("multipass_surface", coInt);
    def->label = L("Apply MultiPass to");
    def->tooltip = L("0 = Both (top + penultimate)\n1 = Top only\n2 = Penultimate only");
    def->min = 0; def->max = 2; def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(0));

    def = this->add("multipass_num_passes", coInt);
    def->label = L("Number of passes");
    def->tooltip = L("1, 2 or 3 passes. 1 pass at reduced ratio prints a single light surface layer (glaze / low-flow effect).");
    def->min = 1; def->max = 3; def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(2));

    def = this->add("multipass_tool_1", coInt);
    def->label = L("Pass 1 tool");
    def->sidetext = L("T0-T3"); def->min = 0; def->max = 3; def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(0));

    def = this->add("multipass_tool_2", coInt);
    def->label = L("Pass 2 tool");
    def->sidetext = L("T0-T3"); def->min = 0; def->max = 3; def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(1));

    def = this->add("multipass_tool_3", coInt);
    def->label = L("Pass 3 tool (-1 = off)");
    def->sidetext = L("T0-T3 or -1"); def->min = -1; def->max = 3; def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(-1));

    def = this->add("multipass_width_ratio_1", coFloat);
    def->label = L("Pass 1 layer ratio");
    def->tooltip = L("Fraction of layer height occupied by pass 1. "
                     "Each pass prints at full line width over the same XY path; "
                     "the ratio controls the sub-layer thickness (and thus mm3/mm). "
                     "Sum of all active pass ratios should be ~1.0 for a solid layer.");
    def->sidetext = L("ratio"); def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.50));

    def = this->add("multipass_width_ratio_2", coFloat);
    def->label = L("Pass 2 layer ratio");
    def->sidetext = L("ratio"); def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.50));

    def = this->add("multipass_width_ratio_3", coFloat);
    def->label = L("Pass 3 layer ratio");
    def->sidetext = L("ratio"); def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.34));

    def = this->add("multipass_vary_pattern", coBool);
    def->label = L("Alternate pass direction");
    def->tooltip = L("Each successive pass reverses the polyline traversal order (180 deg flip).");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("multipass_angle_1", coInt);
    def->label = L("Pass 1 fill angle");
    def->tooltip = L("Custom fill angle for pass 1 (0-359). -1 = follow top surface fill angle.");
    def->sidetext = L("deg  (-1=auto)"); def->mode = comAdvanced;
    def->min = -1; def->max = 359;
    def->set_default_value(new ConfigOptionInt(-1));

    def = this->add("multipass_angle_2", coInt);
    def->label = L("Pass 2 fill angle");
    def->sidetext = L("deg  (-1=auto)"); def->mode = comAdvanced;
    def->min = -1; def->max = 359;
    def->set_default_value(new ConfigOptionInt(-1));

    def = this->add("multipass_angle_3", coInt);
    def->label = L("Pass 3 fill angle");
    def->sidetext = L("deg  (-1=auto)"); def->mode = comAdvanced;
    def->min = -1; def->max = 359;
    def->set_default_value(new ConfigOptionInt(-1));

    def = this->add("multipass_pa_mode", coInt);
    def->label = L("PA mode during MultiPass");
    def->tooltip = L("0 = No changes. 1 = Set PA to custom value. 2 = Set PA to 0.");
    def->mode = comAdvanced;
    def->min = 0; def->max = 2;
    def->set_default_value(new ConfigOptionInt(0));

    def = this->add("multipass_pa_value", coFloat);
    def->label = L("PA value during MultiPass");
    def->tooltip = L("Pressure Advance value when PA mode = 1 (custom).");
    def->sidetext = L("mm"); def->mode = comAdvanced;
    def->min = 0.0; def->max = 2.0;
    def->set_default_value(new ConfigOptionFloat(0.1));

    def = this->add("multipass_fan_1", coInt);
    def->label = L("Pass 1 fan speed");
    def->tooltip = L("Fan speed (0-255) for pass 1. -1 = no change.");
    def->sidetext = L("PWM"); def->mode = comAdvanced;
    def->min = -1; def->max = 255;
    def->set_default_value(new ConfigOptionInt(-1));

    def = this->add("multipass_fan_2", coInt);
    def->label = L("Pass 2 fan speed");
    def->sidetext = L("PWM"); def->mode = comAdvanced;
    def->min = -1; def->max = 255;
    def->set_default_value(new ConfigOptionInt(-1));

    def = this->add("multipass_fan_3", coInt);
    def->label = L("Pass 3 fan speed");
    def->sidetext = L("PWM"); def->mode = comAdvanced;
    def->min = -1; def->max = 255;
    def->set_default_value(new ConfigOptionInt(-1));

    def = this->add("multipass_speed_pct_1", coInt);
    def->label = L("Pass 1 speed %");
    def->tooltip = L("Print speed multiplier via M220 for pass 1. 100 = no change.");
    def->sidetext = L("%"); def->mode = comAdvanced;
    def->min = 1; def->max = 200;
    def->set_default_value(new ConfigOptionInt(100));

    def = this->add("multipass_speed_pct_2", coInt);
    def->label = L("Pass 2 speed %");
    def->sidetext = L("%"); def->mode = comAdvanced;
    def->min = 1; def->max = 200;
    def->set_default_value(new ConfigOptionInt(100));

    def = this->add("multipass_speed_pct_3", coInt);
    def->label = L("Pass 3 speed %");
    def->sidetext = L("%"); def->mode = comAdvanced;
    def->min = 1; def->max = 200;
    def->set_default_value(new ConfigOptionInt(100));

    def = this->add("multipass_gcode_start_1", coString);
    def->label = L("Pass 1 start GCode");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionString(""));

    def = this->add("multipass_gcode_start_2", coString);
    def->label = L("Pass 2 start GCode");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionString(""));

    def = this->add("multipass_gcode_start_3", coString);
    def->label = L("Pass 3 start GCode");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionString(""));

    def = this->add("multipass_gcode_end_1", coString);
    def->label = L("Pass 1 end GCode");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionString(""));

    def = this->add("multipass_gcode_end_2", coString);
    def->label = L("Pass 2 end GCode");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionString(""));

    def = this->add("multipass_gcode_end_3", coString);
    def->label = L("Pass 3 end GCode");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionString(""));

    // NEOTKO_MULTIPASS_PRIME_TAG
    // NEOTKO_MULTIPASS_PRIME_TAG — s58: relabeled as a global ColorStitch wipe reserve.
    // Applies to both Top and Penultimate sublayer primes (MultiPass + ColorStitch + PathBlend).
    // The legacy `penultimate_multipass_prime_volume` is removed; this key is the single source.
    def = this->add("multipass_perimeter_override", coBool);
    def->label = L("Perimeter Override");
    def->tooltip = L("When enabled, perimeters are suppressed at the real layer Z and re-printed "
                     "once per MultiPass sublayer using that sublayer's tool. "
                     "Gives perimeter walls the same per-pass color blending as the top surface fill.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));
    // NEOTKO_MULTIPASS_TAG_END

    // NEOTKO_MULTIPASS_SURFACES_TAG — Penultimate Surface independent MultiPass config
    def = this->add("penultimate_multipass_enabled", coBool);
    def->label = L("Enable Penultimate MultiPass");
    def->category = L("Quality");
    def->tooltip = L("Re-prints the penultimate surface N times with different tools "
                     "and reduced line width, independently of the Top Surface MultiPass config.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("penultimate_multipass_num_passes", coInt);
    def->label = L("Penultimate passes");
    def->min = 1; def->max = 3; def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(2));

    def = this->add("penultimate_multipass_tool_1", coInt);
    def->label = L("Penu pass 1 tool");
    def->sidetext = L("T0-T3"); def->min = 0; def->max = 3; def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(0));

    def = this->add("penultimate_multipass_tool_2", coInt);
    def->label = L("Penu pass 2 tool");
    def->sidetext = L("T0-T3"); def->min = 0; def->max = 3; def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(1));

    def = this->add("penultimate_multipass_tool_3", coInt);
    def->label = L("Penu pass 3 tool (-1 = off)");
    def->sidetext = L("T0-T3 or -1"); def->min = -1; def->max = 3; def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(-1));

    def = this->add("penultimate_multipass_width_ratio_1", coFloat);
    def->label = L("Penu pass 1 layer ratio");
    def->sidetext = L("ratio"); def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.50));

    def = this->add("penultimate_multipass_width_ratio_2", coFloat);
    def->label = L("Penu pass 2 layer ratio");
    def->sidetext = L("ratio"); def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.50));

    def = this->add("penultimate_multipass_width_ratio_3", coFloat);
    def->label = L("Penu pass 3 layer ratio");
    def->sidetext = L("ratio"); def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.34));

    def = this->add("penultimate_multipass_angle_1", coInt);
    def->label = L("Penu pass 1 fill angle");
    def->sidetext = L("deg  (-1=auto)"); def->mode = comAdvanced;
    def->min = -1; def->max = 359;
    def->set_default_value(new ConfigOptionInt(-1));

    def = this->add("penultimate_multipass_angle_2", coInt);
    def->label = L("Penu pass 2 fill angle");
    def->sidetext = L("deg  (-1=auto)"); def->mode = comAdvanced;
    def->min = -1; def->max = 359;
    def->set_default_value(new ConfigOptionInt(-1));

    def = this->add("penultimate_multipass_angle_3", coInt);
    def->label = L("Penu pass 3 fill angle");
    def->sidetext = L("deg  (-1=auto)"); def->mode = comAdvanced;
    def->min = -1; def->max = 359;
    def->set_default_value(new ConfigOptionInt(-1));

    def = this->add("penultimate_multipass_gcode_start_1", coString);
    def->label = L("Penu pass 1 start GCode");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionString(""));

    def = this->add("penultimate_multipass_gcode_start_2", coString);
    def->label = L("Penu pass 2 start GCode");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionString(""));

    def = this->add("penultimate_multipass_gcode_start_3", coString);
    def->label = L("Penu pass 3 start GCode");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionString(""));

    def = this->add("penultimate_multipass_gcode_end_1", coString);
    def->label = L("Penu pass 1 end GCode");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionString(""));

    def = this->add("penultimate_multipass_gcode_end_2", coString);
    def->label = L("Penu pass 2 end GCode");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionString(""));

    def = this->add("penultimate_multipass_gcode_end_3", coString);
    def->label = L("Penu pass 3 end GCode");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionString(""));

    // NEOTKO_MULTIPASS_PRIME_TAG — s58: penultimate_multipass_prime_volume removed.
    // Unified into the global `multipass_prime_volume` (defined above, line ~7042).

    // NEOTKO_MULTIPASS_SURFACES_TAG — Penultimate: independent fan / speed / vary
    def = this->add("penultimate_multipass_vary_pattern", coBool);
    def->label = L("Penu alternate pass direction");
    def->tooltip = L("Each successive penultimate pass reverses the polyline traversal order (180 deg flip).");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("penultimate_multipass_fan_1", coInt);
    def->label = L("Penu pass 1 fan speed");
    def->tooltip = L("Fan speed (0-255) for penultimate pass 1. -1 = no change.");
    def->sidetext = L("PWM"); def->mode = comAdvanced;
    def->min = -1; def->max = 255;
    def->set_default_value(new ConfigOptionInt(-1));

    def = this->add("penultimate_multipass_fan_2", coInt);
    def->label = L("Penu pass 2 fan speed");
    def->tooltip = L("Fan speed (0-255) for penultimate pass 2. -1 = no change.");
    def->sidetext = L("PWM"); def->mode = comAdvanced;
    def->min = -1; def->max = 255;
    def->set_default_value(new ConfigOptionInt(-1));

    def = this->add("penultimate_multipass_fan_3", coInt);
    def->label = L("Penu pass 3 fan speed");
    def->tooltip = L("Fan speed (0-255) for penultimate pass 3. -1 = no change.");
    def->sidetext = L("PWM"); def->mode = comAdvanced;
    def->min = -1; def->max = 255;
    def->set_default_value(new ConfigOptionInt(-1));

    def = this->add("penultimate_multipass_speed_pct_1", coInt);
    def->label = L("Penu pass 1 speed %");
    def->tooltip = L("Print speed multiplier via M220 for penultimate pass 1. 100 = no change.");
    def->sidetext = L("%"); def->mode = comAdvanced;
    def->min = 1; def->max = 200;
    def->set_default_value(new ConfigOptionInt(100));

    def = this->add("penultimate_multipass_speed_pct_2", coInt);
    def->label = L("Penu pass 2 speed %");
    def->tooltip = L("Print speed multiplier via M220 for penultimate pass 2. 100 = no change.");
    def->sidetext = L("%"); def->mode = comAdvanced;
    def->min = 1; def->max = 200;
    def->set_default_value(new ConfigOptionInt(100));

    def = this->add("penultimate_multipass_speed_pct_3", coInt);
    def->label = L("Penu pass 3 speed %");
    def->tooltip = L("Print speed multiplier via M220 for penultimate pass 3. 100 = no change.");
    def->sidetext = L("%"); def->mode = comAdvanced;
    def->min = 1; def->max = 200;
    def->set_default_value(new ConfigOptionInt(100));
    // NEOTKO_MULTIPASS_SURFACES_TAG_END

    // NEOTKO_MULTIPASS_TAG_END

    // NEOTKO_SANDWICH_ENGINE_DEFS_END

    def = this->add("prime_tower_enable_framework", coBool);
    def->label = L("Internal ribs");
    def->tooltip = L("Enable internal ribs to increase the stability of the prime tower.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("wiping_volumes_extruders", coFloats);
    def->label = L("Purging volumes - load/unload volumes");
    def->tooltip = L("This vector saves required volumes to change from/to each tool used on the "
                     "wipe tower. These values are used to simplify creation of the full purging "
                     "volumes below.");
    def->set_default_value(new ConfigOptionFloats { 70., 70., 70., 70., 70., 70., 70., 70., 70., 70.  });

    def = this->add("flush_into_infill", coBool);
    def->category = L("Flush options");
    def->label = L("Flush into objects' infill");
    def->tooltip = L("Purging after filament change will be done inside objects' infills. "
        "This may lower the amount of waste and decrease the print time. "
        "If the walls are printed with transparent filament, the mixed color infill will be seen outside. "
        "It will not take effect, unless the prime tower is enabled.");
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("flush_into_support", coBool);
    def->category = L("Flush options");
    def->label = L("Flush into objects' support");
    def->tooltip = L("Purging after filament change will be done inside objects' support. "
        "This may lower the amount of waste and decrease the print time. "
        "It will not take effect, unless the prime tower is enabled.");
    def->set_default_value(new ConfigOptionBool(true));

    def = this->add("flush_into_objects", coBool);
    def->category = L("Flush options");
    def->label = L("Flush into this object");
    def->tooltip = L("This object will be used to purge the nozzle after a filament change to save filament and decrease the print time. "
        "Colors of the objects will be mixed as a result. "
        "It will not take effect unless the prime tower is enabled.");
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("wipe_tower_bridging", coFloat);
    def->label = L("Maximal bridging distance");
    def->tooltip = L("Maximal distance between supports on sparse infill sections.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(10.));

    def = this->add("wipe_tower_extra_spacing", coPercent);
    def->label = L("Wipe tower purge lines spacing");
    def->tooltip = L("Spacing of purge lines on the wipe tower.\n"
                     "100 = lines touching, side by side.\n"
                     "120 = what the Snapmaker profiles use.\n"
                     "The purge volume does not change: wider spacing spreads\n"
                     "the same plastic over more room, so the tower gets deeper.");
    def->sidetext = "%";
    def->mode = comAdvanced;
    def->min = 100.;
    def->max = 300.;
    def->set_default_value(new ConfigOptionPercent(100.));

    def = this->add("wipe_tower_extra_flow", coPercent);
    def->label = L("Extra flow for purging");
    def->tooltip = L("Extra flow used for the purging lines on the wipe tower. This makes the purging lines thicker or narrower "
                     "than they normally would be. The spacing is adjusted automatically.");
    def->sidetext = "%";
    def->mode = comAdvanced;
    def->min = 100.;
    def->max = 300.;
    def->set_default_value(new ConfigOptionPercent(100.));

    def = this->add("local_z_wipe_tower_purge_lines", coFloat);
    def->label = L("Local-Z mini wipe lines");
    def->tooltip = L("Number of purge lines reserved for each runtime Local-Z wipe tower toolchange. "
                     "Higher values improve cleanup but increase tower depth. "
                     "Only used when Local-Z dithering and the prime tower are enabled.");
    def->sidetext = L("lines");
    def->mode = comAdvanced;
    def->min = 1.0;
    def->set_default_value(new ConfigOptionFloat(3.0));

    // NEOTKO_MULTIPASS_PRIME_TAG — per-region prime volume for sublayer toolchanges
    // (MultiPass / ColorStitch / PathBlend, Top + Penultimate). Read by NeoTower.
    def = this->add("multipass_prime_volume", coFloat);
    def->label = L("Sandwich Purge");
    def->tooltip = L("Volume (mm³) to purge on the wipe tower before each Sandwich "
                     "sublayer toolchange (MultiPass / ColorStitch / PathBlend, Top + Penultimate). "
                     "Set to 0 to disable. Requires a wipe tower (NeoTower or prime tower) active. "
                     "Lower values = thinner / shorter wipe tower; higher values = better purge.");
    def->sidetext = L("mm³");
    def->min = 0; def->max = 200; def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(10.f));

    // NEOTKO_NEOTOWER_TAG_START — NeoTower post-slice wipe tower planner + options
    def = this->add("neotko_wipe_tower", coBool);
    def->label = L("NeoTower (post-slice wipe tower)");
    def->category = L("Prime tower");
    def->tooltip = L("Replace the standard WipeTower2 planner with NeoTower, a post-slice wipe tower "
                     "that sees every toolchange (including MultiPass sublayer primes) before committing "
                     "to any geometry. Produces a globally-optimised, fixed-footprint square tower.\n\n"
                     "Requires enable_prime_tower to be active.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    // F1 sandwich purge compaction. Sandwich/MultiPass sub-layer purges run at
    // microscopic heights (0.04mm): a purge volume laid that thin needs ~5x the
    // area of a normal-height purge, which inflates the tower footprint. This
    // multiplier caps a flow boost applied ONLY to those synthetic toolchange
    // wipes: the head keeps its plane, pushes up to N x the plastic per mm (never
    // above ~nozzle/2 equivalent height) and the purge band shrinks accordingly;
    // the surplus hangs into the hollow tower grid below. 1 = off (bit-identical).
    def = this->add("neotower_purge_compaction", coFloat);
    def->label = L("Sandwich purge compaction");
    def->tooltip = L("Flow-boost cap for sandwich/MultiPass sub-layer purges on the wipe tower. "
                     "Values above 1 compact those thin purges into a narrower band by extruding "
                     "more material per millimeter (the excess hangs into the hollow tower interior), "
                     "reducing the wipe tower footprint. 1 disables compaction. "
                     "Requires test prints to find what your material tolerates.");
    // 18-dic-2026: default 1 (no compaction). Compacted purges came out 0.8 wide on a 0.2 nozzle
    // (Virtual nozzles); a bigger tower is the safe price, NeoTower is on its way out.
    def->mode = comAdvanced;
    def->min = 1.0;
    def->max = 5.0;
    def->set_default_value(new ConfigOptionFloat(1.));

    // tower type selector (decisión s103). Sandwich / single-filament MultiPass
    // still auto-promotes to NeoTower regardless (neotko_forces_tower in
    // Print.cpp) — this selects the planner for plain multi-tool scenes and
    // exposes the NeoTower-only options below.
    def = this->add("neotko_tower_type", coEnum);
    def->label = L("Tower type");
    def->category = L("Prime tower");
    def->tooltip = L("Wipe tower planner.\n"
                     "1. Classic: the standard WipeTower2 planner.\n"
                     "2. NeoTower: post-slice planner that sees every toolchange (including "
                     "sandwich sub-layer primes) before committing to any geometry. Fixed "
                     "footprint, delta-Z aware, with zigurat taper and purge compaction options.\n\n"
                     "Sandwich/MultiPass scenes use NeoTower automatically regardless of this setting.");
    def->enum_keys_map = &ConfigOptionEnum<NeoTowerType>::get_enum_values();
    def->enum_values.emplace_back("classic");
    def->enum_values.emplace_back("neotower");
    def->enum_labels.emplace_back("Classic");
    def->enum_labels.emplace_back("NeoTower");
#ifdef NEOTKO_PRIVATE_TOWER
#include "neotko_private/print_config_tower_type.inc"
#endif
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionEnum<NeoTowerType>(nttClassic));

    // zigurat taper option (decisión s103: OPCIÓN del tipo NeoTower; default ON =
    // safe wall-on-wall, OFF = less material/time).
    def = this->add("neotower_zigurat", coBool);
    def->label = L("Zigurat taper");
    def->category = L("Prime tower");
    def->tooltip = L("Limit how fast the NeoTower footprint may shrink between consecutive "
                     "real layers (one perimeter width per side), so every wall ring rests "
                     "on the ring below (wall-on-wall). Disable to save material and time at "
                     "the cost of rings partially supported by the sparse grid.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(true));

#ifdef NEOTKO_PRIVATE_TOWER
#include "neotko_private/print_config_defs.inc"
#endif

    // NEOTKO_NEOTOWER_TAG s310 — "visit the tower, deposit nothing". On a multi-tool
    // machine the real filament swap is done by the printer macro (SM_PRINT_PREEXTRUDE_
    // FILAMENT on the U1); the tower ramming is an after-print deposit that is redundant
    // there and eats the box depth the useful pre-print wipe needs (NEOTOWER.md #7).
    // Turning ramming off in the FILAMENT profile removes the ramming travel too, so the
    // toolchange ends up happening over the part. This option keeps the visit (travel to
    // the tower + wipe) and zeroes only the ramming deposit and its reserved depth —
    // the same gate s79b already applies per-TC to sandwich sublayers (skip_ramming),
    // now for every NeoTower toolchange.
    def = this->add("neotower_no_ramming", coBool);
    def->label = L("Skip ramming (keep tower visit)");
    def->category = L("Prime tower");
    def->tooltip = L("Zero the ramming purge on every NeoTower toolchange while keeping the travel "
                     "to the wipe tower before the swap. On multi-tool printers the filament change "
                     "is performed by the machine itself, so the ramming deposit only wastes material "
                     "and eats the depth the useful pre-print wipe needs. Unlike disabling ramming in "
                     "the filament profile, the toolchange still happens over the wipe tower and never "
                     "over the part.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    // NEOTKO_NEOTOWER_TAG — Variable Layer Height (Experimental). NeoTower planner (s361: no longer LibreMode only).
    // When on, the slicer drops the prime-tower uniform-layer-height blocks: it no longer
    // refuses to slice a scene that mixes objects of different layer heights, nor a scene that
    // combines adaptive/variable layer height with more than one filament. NeoTower purges at
    // per-layer delta-Z so it can handle those layouts; the Classic wipe tower cannot, which is
    // why this is gated to the NeoTower planner.
    def = this->add("neotower_variable_layer_height", coBool);
    def->label = L("Variable layer height");
    def->category = L("Prime tower");
    def->tooltip = L("NeoTower tower type only.\n"
                     "When enabled, the slicer stops blocking the wipe tower when:\n"
                     "- the scene mixes objects with different layer heights,\n"
                     "- adaptive/variable layer height is used with more than\n"
                     "  one filament.\n"
                     "NeoTower purges each toolchange at the real height of\n"
                     "its layer. The Classic tower cannot, so this does nothing\n"
                     "with Tower type = Classic.");
#ifdef NEOTKO_PRIVATE_TOWER
#include "neotko_private/print_config_tooltips.inc"
#endif
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    // NEOTKO_GRAVITY_TAG s363 — «Stacked objects: real layers». Mando único de las capas de las
    // piezas apiladas (Gravity::land_layers_on_base / land_layers_on_top): la que apoya en otra
    // nace en su base y la que tiene otra encima acaba en su techo. Sólo actúa con True Objects y
    // con «Variable layer height» en una torre del planificador NeoTower (lo comprueba Print::apply()).
    def = this->add("neotko_stacked_real_layers", coBool);
    def->label = L("Stacked objects: real layers");
    def->category = L("Prime tower");
    def->tooltip = L("For objects stacked on top of each other (True Objects).\n"
                     "An object resting on another starts its layers exactly\n"
                     "at its own base, and the object underneath prints up to\n"
                     "its real height, so nothing is left hanging in the air\n"
                     "or printed as a bridge.\n"
                     "To do that the last layers of the lower object change\n"
                     "height slightly, and each object keeps its own layer\n"
                     "height. That is why it needs \"Variable layer height\".");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));
    // NEOTKO_NEOTOWER_TAG_END

    // NEOTKO_MIXEDFIL_SANDWICH_TAG — slice-time mirror of app_config "neotko_td_1".."_4"
    // (GUI-only TD scalars per tool). Injected by the GUI at update_background_process;
    // hidden/dev, not a user-facing print setting.
    def = this->add("neotko_td_mirror", coFloats);
    def->label = L("Neotko TD mirror (slice-time)");
    def->tooltip = L("Internal: slice-time copy of the per-tool TD scalars so the engine can "
                     "build ColorSci materials without reading app_config.");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionFloats{1.f, 1.f, 1.f, 1.f});

    // NEOTKO_VNOZZLE_TAG — slice-time mirrors of «Virtual nozzles (Experimental)» (Bed and
    // Nozzle Extras). Hidden (comDevelop), never saved in a profile. Default off = stock.
    def = this->add("neotko_vnozzle_enabled", coBool);
    def->label = L("Virtual nozzles (slice-time)");
    def->tooltip = L("Internal: true while \"Virtual nozzles\" is active. nozzle_diameter then holds "
                     "the physical nozzles and the declared ones are kept for the G-code header.");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("neotko_vnozzle_declared", coFloats);
    def->label = L("Declared nozzle diameters (slice-time)");
    def->tooltip = L("Internal: the nozzle diameters of the printer profile, written to the G-code "
                     "header while \"Virtual nozzles\" is active.");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionFloats());

    def = this->add("neotko_vnozzle_width_pct", coFloats);
    def->label = L("Per-nozzle line width (slice-time)");
    def->tooltip = L("Internal: while \"Virtual nozzles\" is active every line width is automatic: "
                     "Orca's auto width for the tool's physical nozzle times this percentage, per tool. "
                     "The widths of the process and of the objects are ignored.");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionFloats());

    def = this->add("neotko_vnozzle_ref_width", coFloats);
    def->label = L("Per-nozzle base widths (slice-time)");
    def->tooltip = L("Internal: line widths of the process preset chosen as «Base» for each tool, 6 per tool "
                     "(outer wall, inner wall, sparse infill, solid infill, top surface, support), in mm; "
                     "0 = Orca's automatic width. They are the 100 % of the tool's width %.");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionFloats());

    def = this->add("neotko_vnozzle_auto", coBool);
    def->label = L("Virtual nozzles automatic adjustment (slice-time)");
    def->tooltip = L("Internal: on, every line width is automatic per tool and wall loops keep the wall "
                     "thickness; off, the widths of the process and of the objects are used.");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionBool(true));

    def = this->add("neotko_vnozzle_pass_pct", coFloat);
    def->label = L("Imaginary layers line width (slice-time)");
    def->tooltip = L("Internal: while \"Virtual nozzles\" is active, extra percentage on the line width "
                     "of sub-layers (MultiPass, Sandwich, ColorStitch, stickers) and their walls.");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionFloat(100.));

    // Project copy of the whole Virtual nozzles panel ("key=value" lines of its app_config keys),
    // saved in the 3MF; restored into app_config when the project is opened. Never sliced.
    def = this->add("neotko_vnozzle_project", coString);
    def->label = L("Virtual nozzles (project)");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionString(""));

    def = this->add("neotko_vnozzle_first_layer", coFloats);
    def->label = L("Per-nozzle first layer (slice-time)");
    def->tooltip = L("Internal: highest first layer each nozzle may print while \"Virtual nozzles\" is "
                     "active. An object whose nozzle is finer than the global first layer splits it "
                     "into equal layers.");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionFloats());

    def = this->add("idle_temperature", coInts);
    def->label = L("Idle temperature");
    def->tooltip = L("Nozzle temperature when the tool is currently not used in multi-tool setups. "
                     "This is only used when 'Ooze prevention' is active in Print Settings. Set to 0 to disable.");
    def->sidetext = u8"\u2103" /* °C */;	// degrees Celsius, don't need translation
    def->min = 0;
    def->max = max_temp;
    def->set_default_value(new ConfigOptionInts{0});

    def = this->add("filament_tower_ironing_area", coFloats);
    def->label = L("Tower ironing area");
    def->tooltip = L("Ironing area for prime tower interface layer (where different materials meet).");
    def->sidetext = L("mm²");
    def->min = 0;
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionFloats{4.});

    def = this->add("filament_adhesiveness_category", coInts);
    def->label = L("Adhesiveness Category");
    def->tooltip = L("Filament category");
    def->min = 0;
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionInts{ 100 });

    def = this->add("xy_hole_compensation", coFloat);
    def->label = L("X-Y hole compensation");
    def->category = L("Quality");
    def->tooltip = L("Holes in objects will expand or contract in the XY plane by the configured value. "
                     "Positive values make holes bigger, negative values make holes smaller. "
                     "This function is used to adjust sizes slightly when the objects have assembling issues.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0));

    def = this->add("xy_contour_compensation", coFloat);
    def->label = L("X-Y contour compensation");
    def->category = L("Quality");
    def->tooltip = L("Contours of objects will expand or contract in the XY plane by the configured value. "
                     "Positive values make contours bigger, negative values make contours smaller. "
                     "This function is used to adjust sizes slightly when the objects have assembling issues.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0));

    def = this->add("hole_to_polyhole", coBool);
    def->label = L("Convert holes to polyholes");
    def->category = L("Quality");
    def->tooltip = L("Search for almost-circular holes that span more than one layer and convert the geometry to polyholes."
                     " Use the nozzle size and the (biggest) diameter to compute the polyhole."
                     "\nSee http://hydraraptor.blogspot.com/2011/02/polyholes.html");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("hole_to_polyhole_threshold", coFloatOrPercent);
    def->label = L("Polyhole detection margin");
    def->category = L("Quality");
    // xgettext:no-c-format, no-boost-format
    def->tooltip = L("Maximum defection of a point to the estimated radius of the circle."
                     "\nAs cylinders are often exported as triangles of varying size, points may not be on the circle circumference."
                     " This setting allows you some leeway to broaden the detection."
                     "\nIn mm or in % of the radius.");
    def->sidetext = L("mm or %");
    def->max_literal = 10;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloatOrPercent(0.01, false));

    def = this->add("hole_to_polyhole_twisted", coBool);
    def->label = L("Polyhole twist");
    def->category = L("Quality");
    def->tooltip = L("Rotate the polyhole every layer.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(true));

    def = this->add("thumbnails", coString);
    def->label = L("G-code thumbnails");
    def->tooltip = L("Picture sizes to be stored into a .gcode and .sl1 / .sl1s files, in the following format: \"XxY, XxY, ...\"");
    def->mode = comAdvanced;
    def->gui_type = ConfigOptionDef::GUIType::one_string;
    def->set_default_value(new ConfigOptionString("48x48/PNG,300x300/PNG"));

    def = this->add("thumbnails_format", coEnum);
    def->label = L("Format of G-code thumbnails");
    def->tooltip = L("Format of G-code thumbnails: PNG for best quality, JPG for smallest size, QOI for low memory firmware.");
    def->mode = comAdvanced;
    def->enum_keys_map = &ConfigOptionEnum<GCodeThumbnailsFormat>::get_enum_values();
    def->enum_values.push_back("PNG");
    def->enum_values.push_back("JPG");
    def->enum_values.push_back("QOI");
    def->enum_values.push_back("BTT_TFT");
    def->enum_values.push_back("COLPIC");
    def->enum_labels.push_back("PNG");
    def->enum_labels.push_back("JPG");
    def->enum_labels.push_back("QOI");
    def->enum_labels.push_back("BTT TT");
    def->enum_labels.push_back("ColPic");
    def->set_default_value(new ConfigOptionEnum<GCodeThumbnailsFormat>(GCodeThumbnailsFormat::PNG));

    def = this->add("use_relative_e_distances", coBool);
    def->label = L("Use relative E distances");
    def->tooltip = L("Relative extrusion is recommended when using \"label_objects\" option. "
                   "Some extruders work better with this option unchecked (absolute extrusion mode). "
                   "Wipe tower is only compatible with relative mode. It is recommended on "
                   "most printers. Default is checked.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(true));

    def = this->add("wall_generator", coEnum);
    def->label = L("Wall generator");
    def->category = L("Quality");
    def->tooltip = L("Classic wall generator produces walls with constant extrusion width and for "
        "very thin areas is used gap-fill. "
        "Arachne engine produces walls with variable extrusion width.");
    def->enum_keys_map = &ConfigOptionEnum<PerimeterGeneratorType>::get_enum_values();
    def->enum_values.push_back("classic");
    def->enum_values.push_back("arachne");
    def->enum_values.push_back("neoarachne"); // NEOTKO_NEOARACHNE_TAG Inc0 (port s134)
    def->enum_values.push_back("neostroke");  // NEOTKO_NEOSTROKE_TAG s332
    def->enum_labels.push_back(L("Classic"));
    def->enum_labels.push_back(L("Arachne"));
    def->enum_labels.push_back(L("NeoArachne")); // NEOTKO_NEOARACHNE_TAG Inc0 — gated to LibreMode in Inc 1
    def->enum_labels.push_back(L("NeoStroke"));  // NEOTKO_NEOSTROKE_TAG s332
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionEnum<PerimeterGeneratorType>(PerimeterGeneratorType::Arachne));

    // NEOTKO_NEOARACHNE_TAG Inc1 (port s134) — per-feature wall source selectors.
    // Visible in UI (via toggle_line) only when wall_generator == NeoArachne && LibreMode active.
    auto add_neoarachne_wallsource = [this](const char* key, const std::string& label,
                                            const std::string& tooltip,
                                            NeoArachneWallSource def_val,
                                            bool allow_off) {
        ConfigOptionDef* d = this->add(key, coEnum);
        d->label = label;
        d->category = L("Quality");
        d->tooltip = tooltip;
        d->enum_keys_map = &ConfigOptionEnum<NeoArachneWallSource>::get_enum_values();
        d->enum_values.push_back("classic");
        d->enum_values.push_back("arachne_stock");
        d->enum_values.push_back("arachne_neotkoedge");
        d->enum_labels.push_back(L("Classic"));
        d->enum_labels.push_back(L("Arachne (stock)"));
        d->enum_labels.push_back(L("Arachne (NeotkoEdge)"));
        if (allow_off) {
            d->enum_values.push_back("off");
            d->enum_labels.push_back(L("Off"));
        }
        // NEOTKO_NEOSTROKE_TAG s335 — NeoStroke YA NO se elige desde aquí. Es un generador propio
        // (4º valor de `wall_generator`), así que ofrecerlo además como fuente de muro interior de
        // NeoArachne era una segunda puerta a lo mismo. El valor sigue en el enum y en
        // `s_keys_map_NeoArachneWallSource` a propósito: un 3mf/preset viejo que lo lleve guardado
        // tiene que seguir CARGANDO sin romper. Simplemente ya no se puede seleccionar.
        d->mode = comAdvanced;
        d->set_default_value(new ConfigOptionEnum<NeoArachneWallSource>(def_val));
    };
    add_neoarachne_wallsource("neoarachne_outer_wall",
        L("NA — outer wall source"),
        L("Engine that emits the outer perimeter when wall_generator = NeoArachne. "
          "Classic = constant width, clean surface (Neotko Hybrid v2 default). "
          "Arachne variants = variable-width outer (may exhibit width breathing along the contour). "
          "Off is not allowed for the outer wall."),
        NeoArachneWallSource::Classic, /*allow_off=*/false);
    // NEOTKO_NEOARACHNE_TAG v3-spine (s323) — default Classic (walls of constant width + spine).
    add_neoarachne_wallsource("neoarachne_inner_walls",
        L("NA — inner walls source"),
        L("Engine that emits all interior perimeters (everything past the outer). "
          "Classic (default) = constant-width walls placed only where they fit, and whatever is "
          "left inside is printed as a single variable-width line when it fits in one (see "
          "\"Single-line fill\"). Arachne variants = variable-width beading, kept for comparison."),
        NeoArachneWallSource::Classic, /*allow_off=*/false);
    add_neoarachne_wallsource("neoarachne_gap_fill",
        L("NA — gap-fill source"),
        L("Engine for the dedicated gap-fill pass. In Neotko Hybrid v2 this is Off "
          "because Arachne already integrates gap-fill into its inner wall pass. "
          "Set to Arachne (NeotkoEdge) to enable the legacy 3-pass mode (outer + "
          "inner Classic + dedicated Arachne gap-fill — slower, only useful for "
          "specific edge cases)."),
        NeoArachneWallSource::Off, /*allow_off=*/true);

    // NEOTKO_NEOARACHNE_TAG Inc1 — Edge Closure (S3D heritage).
    def = this->add("neoarachne_allowed_overlap_pct", coPercent);
    def->label = L("NA — allowed perimeter overlap");
    def->category = L("Quality");
    def->tooltip = L("Percentage of the outer perimeter spacing by which the Arachne first "
        "interior bead is allowed to overlap the Classic outer perimeter. Default 0% — the "
        "seam between Classic outer and Arachne first inner is already closed by the spacing "
        "math (~11% structural overlap from line-width vs spacing). Raising this above 0% "
        "pushes Arachne further into the outer ring → tends to over-extrude that band. Use "
        "small positive values (5–15%) only if you see a visible seam on letters/curves. "
        ">70% will merge adjacent paths and cause heavy blobs. Only applies when "
        "outer=Classic + inner=Arachne*.");
    def->sidetext = L("%");
    def->min = 0;
    def->max = 100;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionPercent(0));

    def = this->add("neoarachne_min_bead_width_pct", coPercent);
    def->label = L("Min Line Width");
    def->category = L("Quality");
    def->tooltip = L("Minimum variable-width bead emitted by Arachne, as a percentage of "
        "nozzle diameter. Default 40%% (= 0.16 mm with a 0.4 mm nozzle) — low enough to let "
        "thin features survive as is_odd / gap_infill beads, but high enough to avoid "
        "sub-bead-width Widening micro-deposits. Higher values (70–90%%) force Widening to "
        "widen thin features UP to this minimum → blobs by accumulation. Below ~25%% extruders "
        "with long Bowden tubes may skip steps. Recommended range 30–50%%.");
    def->sidetext = L("% of nozzle");
    def->min = 5;
    def->max = 100;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionPercent(40));

    // NEOTKO_NEOARACHNE_TAG Inc1 — max bead width ceiling (s96).
    def = this->add("neoarachne_max_bead_width_pct", coPercent);
    def->label = L("Max Line Width");
    def->category = L("Quality");
    def->tooltip = L("Ceiling on variable-width beads — Arachne will split a bead into two "
        "narrower ones once it would grow above this percentage of nozzle diameter. Acts as an "
        "upper limit on top of Arachne's natural derivation: if the auto-derived split point is "
        "already below this ceiling, this setting has no effect. Lower it to force more, narrower "
        "beads — useful with fine nominal line widths. Default 200%% = effectively \"auto\". Above "
        "200%% the deposit per pass exceeds what the extruder/nozzle can lay down. Only applies "
        "when wall_generator = NeoArachne.");
    def->sidetext = L("% of nozzle");
    def->min = 100;
    def->max = 200;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionPercent(200));

    def = this->add("neoarachne_min_feature_size_pct", coPercent);
    def->label = L("Min Feature Threshold");
    def->category = L("Quality");
    def->tooltip = L("Geometry thinner than this percentage of nozzle diameter is discarded by "
        "Arachne. Default 10%% (= 0.04 mm with a 0.4 mm nozzle) — accepts even very thin features "
        "and emits them as is_odd / gap_infill beads. Higher values (50–90%%) discard thin "
        "features entirely, but anything between this floor and min_bead_width gets WIDENED to "
        "min_bead_width → over-deposit in transition zones. Must be ≤ minimum bead width (the "
        "validator swaps them if you invert). Recommended range 0–20%%.");
    def->sidetext = L("% of nozzle");
    def->min = 1;
    def->max = 100;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionPercent(10));

    def = this->add("neoarachne_keep_short_tails", coBool);
    def->label = L("Preserve Thin Edges");
    def->category = L("Quality");
    def->tooltip = L("Suppresses Arachne's removeSmallLines post-process, which normally discards "
        "extrusion segments shorter than half the smallest line width along that polyline. Those "
        "segments are typically the closure tails that approach the outer perimeter — exactly "
        "what we want to keep for clean seam closing. Disable only if you see speckled artifacts "
        "from extremely short segments.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(true));

    // NEOTKO_NEOARACHNE_TAG fase3 — pin outer wall width.
    def = this->add("neoarachne_pin_outer_width", coBool);
    def->label = L("Pin Outer Wall Width");
    def->category = L("Quality");
    def->tooltip = L("When the outer or inner wall source is \"Arachne (NeotkoEdge)\" and the bead "
        "count for a region is 1 or 2, force the outer wall width to the nominal nozzle width "
        "exactly. Upstream Arachne (via RedistributeBeadingStrategy) already pins the outer width "
        "for bead counts of 3 or more; this extends the same constant-width behaviour to the "
        "thinnest regions (1-2 beads), where it otherwise \"breathes\" as thickness/bead_count. "
        "Disable to fall back to stock Arachne behaviour for those thin regions.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(true));

    // NEOTKO_NEOARACHNE_TAG Inc1 — bead-count hysteresis.
    def = this->add("neoarachne_bead_count_hysteresis_pct", coPercent);
    def->label = L("Wall Count Stability");
    def->category = L("Quality");
    def->tooltip = L("Spatial hysteresis applied to Arachne's bead-count transition thresholds "
        "when the inner or outer walls are set to \"Arachne (NeotkoEdge)\". Expressed as a %% of "
        "the outer wall width. The N→N+1 transition is delayed by this amount, so borderline "
        "strokes stop oscillating between bead counts along their length (the classic Arachne "
        "\"breathing\" artifact). Higher = more deadband; 0 disables. Typical 10–25%%.");
    def->sidetext = L("%");
    def->min = 0;
    def->max = 100;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionPercent(20));

    // NEOTKO_NEOARACHNE_TAG Inc1 — transition filter distance.
    def = this->add("neoarachne_transition_filter_dist_mm", coFloat);
    def->label = L("Wall Blend Distance");
    def->category = L("Quality");
    def->tooltip = L("SkeletalTrapezoidation transition smoothing distance in mm. Controls how "
        "Arachne smooths bead-count transitions along the medial axis. Upstream Arachne hardcodes "
        "this to 100 mm. Lower values (20-50 mm) produce sharper, more localised transitions; "
        "higher values smooth over a longer region. 50-100 mm works well for most cases.");
    def->sidetext = L("mm");
    def->min = 1;
    def->max = 500;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(100.0));

    // NEOTKO_NEOARACHNE_TAG v3-spine (s323) — single-line fill ("spine"), Simplify3D style.
    def = this->add("neoarachne_spine", coBool);
    def->label = L("NA — single-line fill");
    def->category = L("Quality");
    def->tooltip = L("With inner walls = Classic: whatever is left inside the walls is printed as ONE "
        "line along its centre, with a width that follows the gap, whenever the whole gap fits in a "
        "line no wider than the maximum below. Wider areas go to infill as usual. This replaces the "
        "short cross-hatched infill strokes and gap-fill fragments in narrow pockets (small letters). "
        "Disable to get plain Classic walls + Classic gap fill.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(true));

    def = this->add("neoarachne_spine_min_width_pct", coPercent);
    def->label = L("NA — single-line min width");
    def->category = L("Quality");
    def->tooltip = L("Floor of the single-line fill, as a percentage of the inner wall line width. "
        "Where the gap is narrower than this, the line is still printed at this width, so the tips "
        "of a pocket get filled instead of being dropped. Simplify3D equivalent: single extrusion "
        "minimum width.");
    def->sidetext = L("% of line width");
    def->min = 1;     // s323: deliberately permissive (S3D style) — the user may hit the wall
    def->max = 200;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionPercent(50));

    def = this->add("neoarachne_spine_max_width_pct", coPercent);
    def->label = L("NA — single-line max width");
    def->category = L("Quality");
    def->tooltip = L("Ceiling of the single-line fill, as a percentage of the inner wall line width. "
        "A gap that fits entirely under this width becomes one line; if any part is wider, the "
        "area goes to infill. The line is never split in two. Simplify3D equivalent: single "
        "extrusion maximum width.");
    def->sidetext = L("% of line width");
    def->min = 50;    // s323: deliberately permissive (S3D style); Orca still caps the speed of
    def->max = 1000;  // wide lines by the filament's max volumetric speed
    def->mode = comAdvanced;
    // s323: 300 — Orca's wall spacing (0.357 @0.4) leaves a wider gap than S3D's (0.40), so the
    // same pocket needs a higher ceiling than S3D's 200 % to become a single line.
    def->set_default_value(new ConfigOptionPercent(300));

    def = this->add("neoarachne_spine_min_length", coFloat);
    def->label = L("NA — single-line min length");
    def->category = L("Quality");
    def->tooltip = L("Single-line fill paths shorter than this are dropped. Simplify3D equivalent: "
        "single extrusion minimum length.");
    def->sidetext = L("mm");
    def->min = 0;
    def->max = 10;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.1));

    // s323: was a bool tied to the min width; with min 10 % the cracks came back. Now its own threshold.
    def = this->add("neoarachne_spine_sliver_pct", coPercent);
    def->label = L("NA — single-line: slivers below");
    def->category = L("Quality");
    def->tooltip = L("A gap that never gets this wide anywhere (percentage of the inner wall line width) is "
        "not a pocket, it is a crack between two passes of the same wall, typically inside the narrow "
        "tail of a letter. Such cracks are not filled, which removes the thin \"gap fill\" strokes. "
        "Independent of the single-line minimum width, which only sets how thin the tip of a real "
        "pocket is printed. 0 = fill every crack, like Simplify3D does.");
    def->sidetext = L("% of line width");
    def->min = 0;
    def->max = 100;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionPercent(35));

    // NEOTKO_NEOSTROKE_TAG C5b (s325) — ganchos de esquina (ver NeoStroke.cpp y el §9 del
    // pre-plan). Interruptor de prueba: cambia dos puertas a la vez, la poda del esqueleto y el
    // largo mínimo de una línea que nace en un cruce.
    def = this->add("neostroke_corner_hooks", coBool);
    def->label = L("NS — reach into corners");
    def->category = L("Quality");
    def->tooltip = L("Print the short skeleton spurs that die into a junction: the armpits of an H, "
        "the corners of a flat stem end. They are wedges that start thin and grow, and they weld the "
        "corner where two walls meet. Simplify3D prints them as hooks hanging off a longer path, which "
        "is why their own length never matters there. Off by default: whether they help or leave a blob "
        "is something only a real print can tell.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(true));

    // NEOTKO_NEOSTROKE_TAG s326 — suelo y techo del ancho de NeoStroke.
    def = this->add("neostroke_min_width_pct", coPercent);
    def->label = L("NS — thinnest line at tips");
    def->category = L("Quality");
    def->tooltip = L("Thinnest a NeoStroke line may get inside a continuous path, as a percentage of the reference line width. Short detail paths follow NS — thinnest small detail instead.");
    def->sidetext = "% of reference";
    def->min = 1;
    def->max = 100;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionPercent(23));

    def = this->add("neostroke_max_width_pct", coPercent);
    def->label = L("NS — target line width");
    def->category = L("Quality");
    def->tooltip = L("Widest a NeoStroke line may get, as a percentage of the reference line width. This decides how "
        "many lines a stroke gets: a stroke is split into as many lines as needed to keep each one under this "
        "width. Lower = more, thinner lines.");
    def->sidetext = "% of reference";
    def->min = 50;
    def->max = 300;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionPercent(100));

    // NEOTKO_NEOSTROKE_TAG s331c — la referencia contra la que se miden TODOS los % de NeoStroke.
    def = this->add("neostroke_width_ref", coFloat);
    def->label = L("NS — reference line width");
    def->category = L("Quality");
    def->tooltip = L("The width that every NeoStroke percentage is measured against: the minimum and maximum "
        "width, the thinnest small detail, the widest line allowed and the start of the extra flow. 0 means "
        "automatic, which is the internal solid infill line width, the flow NeoStroke actually prints with. Set "
        "a value in millimetres to decide what 100 % means yourself, which is what a different nozzle needs. "
        "Note that what is compared against it is the SPACING of a line, not its printed width: the printed "
        "width carries an extra layer height times (1 - pi/4) on top. So 100 % is a line that takes up as much "
        "room as one solid infill line.");
    def->sidetext = L("mm");
    def->min = 0;
    def->max = 5;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.32));

    // NEOTKO_NEOSTROKE_TAG s329 — el cordón más fino que la máquina sabe hacer de verdad.
    def = this->add("neostroke_detail_min_pct", coPercent);
    def->label = L("NS — thinnest small detail");
    def->category = L("Quality");
    def->tooltip = L("Thinnest line NeoStroke may lay for a detail, as a percentage of the reference line width. A "
        "detail is a short path or a residual fill: a gap that cannot take a line at least this wide is left "
        "empty instead of being widened over material that is already there. A 0.4 nozzle can lay about 0.25, so "
        "the default is 70 %. Raise it towards 100 % if thin details come out broken; lower it if small gaps are "
        "being left unfilled. This does not affect the lines of a stroke, which are governed by the minimum and "
        "maximum width.");
    def->sidetext = "% of reference";
    def->min = 20;
    def->max = 150;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionPercent(70));

    // NEOTKO_NEOSTROKE_TAG s331 — curva de overlap. Ver `curve_overlap()` en NeoStroke.cpp.
    def = this->add("neostroke_curve_overlap", coPercent);
    def->label = L("NS — extra flow on wide lines");
    def->category = L("Quality");
    def->tooltip = L("Extra overlap between NeoStroke lines, where a line is both wider than the nozzle and "
        "following a curve. The plan already covers the gap exactly at any ceiling, but a bead wider than the "
        "nozzle laid along a curve does not merge with its neighbour the way the model assumes, and a seam "
        "opens. This widens those beads, which adds the same percentage of plastic: it is deliberate "
        "over-extrusion, and only where it is needed. Straight lines, and lines at or below nozzle width, are "
        "not touched. 0 disables it. 10 % should be enough; above that expect visible over-extrusion against "
        "the outer wall.");
    def->sidetext = "%";
    def->min = 0;
    def->max = 50;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionPercent(2));

    // NEOTKO_NEOSTROKE_TAG s339 — TEST25: tres mejoras, apagadas por defecto (= el G-code de hoy).
    def = this->add("neostroke_lane_overlap", coPercent);
    def->label = L("NS — overlap between lines");
    def->category = L("Quality");
    def->tooltip = L("NeoStroke plans its lines exactly side by side: they touch but do not overlap, and on glossy "
        "filament the join shows as a groove, or lets light through against a lamp. This adds the same small "
        "percentage of plastic to every NeoStroke line, so each one reaches a little over its neighbour. Unlike "
        "extra flow in curves, it is spread evenly and does not pile up where the path turns tight. "
        "0 disables it. Try 3-5 % with the curve extra flow at 0.");
    def->sidetext = "%";
    def->min = 0;
    def->max = 20;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionPercent(0));

    def = this->add("neostroke_end_at_junctions", coBool);
    def->label = L("NS — end paths at junctions");
    def->category = L("Quality");
    def->tooltip = L("Where several NeoStroke paths meet (a fork, a change in the number of lines), print them so "
        "they END there and start at their free end. A path that starts has no pressure yet after the travel; "
        "two or three starting in the same spot leave a hole (TEST25, the top of every ring). Paths that end "
        "together arrive with pressure and close. Off: paths start on their wide side.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(true));

    // s339b (TEST26) — sustituye al refuerzo de caudal del arranque, que hacía el hueco de la G (zonas 5, 6 y 7).
    def = this->add("neostroke_lead_in", coFloat);
    def->label = L("NS — lead-in before each start");
    def->category = L("Quality");
    def->tooltip = L("After a travel the nozzle has no pressure yet, and the first bit of a NeoStroke line comes out "
        "short or not at all: a small hole at every start. With a lead-in, each path starts this far AHEAD on its "
        "own line and runs back to the real start before going on. The weak first bit lands on a stretch that is "
        "printed again right after, so the real start already has pressure. Glossy PLA needs it more than matte "
        "PLA, which spreads and closes on its own. 0 disables it.");
    def->sidetext = "mm";
    def->min = 0;
    def->max = 3;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.4));

    // NEOTKO_NEOSTROKE_TAG s342 — AJUSTES POR ISLA. Texto, una isla por línea: «nombre|x|y|clave=valor;…», x/y en mm
    // en coordenadas del objeto. Lo escribe el gizmo NeoStroke Preview; formato en NeoArachne/NeoStrokeIslands.hpp.
    def = this->add("neostroke_island_overrides", coString);
    def->label = L("NS — per-island settings");
    def->category = L("Quality");
    def->tooltip = L("NeoStroke settings for single islands of this object (a letter, a piece of a logo). Each entry is "
        "a point inside the island plus the settings it changes; on every layer, the island that contains the point "
        "uses them. Edit it in the NeoStroke Preview gizmo.");
    def->mode = comDevelop;
    def->set_default_value(new ConfigOptionString(""));

    // NEOTKO_NEOSTROKE_TAG s331 — la FORMA de la curva. Solo hacen algo con el overlap encendido.
    def = this->add("neostroke_max_bead_pct", coPercent);
    def->label = L("NS — widest line allowed");
    def->category = L("Quality");
    def->tooltip = L("No NeoStroke line is ever wider than this, as a percentage of the reference line width. A bead "
        "much wider than the nozzle does not lie flat and its edges do not merge with the neighbour, so this is "
        "a physical limit of the hot end, not a preference. It is enforced by using MORE lines, never by "
        "trimming a line: trimming would leave the gap the lines were placed to fill. It also caps the tips, the "
        "details and the residual fills, where there is nothing to share and a wide line is just a blob.");
    def->sidetext = "% of reference";
    def->min = 50;
    def->max = 250;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionPercent(155));

    def = this->add("neostroke_max_stroke_width", coFloat);
    def->label = L("NS — widest shape handled");
    def->category = L("Quality");
    def->tooltip = L("Widest gap NeoStroke will treat as a stroke, in millimetres, measured after the outer wall "
        "is taken out. Anything wider is a solid area of an ordinary part, not a stroke, and is left to the "
        "normal infill. This is a width and not a line count on purpose: a line count made the same shape fall "
        "to the infill or not depending on the maximum line width, which has nothing to do with how wide the "
        "shape is.");
    def->sidetext = L("mm");
    def->min = 0.5;
    def->max = 30;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(5.));

    // NEOTKO_NEOSTROKE_TAG s340 — modo banda. Ver NeoStrokeField.cpp (`field_lanes`).
    def = this->add("neostroke_band_mm", coFloat);
    def->label = L("NS — limit to a band");
    def->category = L("Quality");
    def->tooltip = L("0 = auto: NeoStroke fills every stroke from wall to wall, as always.\n"
        "Above 0, NeoStroke only fills this many millimetres inside the wall, and the middle of wide areas is "
        "left to the normal infill. Useful on logos with large flat areas, where following the shape all the "
        "way in looks busy.\n"
        "Strokes narrower than twice this value are filled completely, so small lettering does not change.");
    def->sidetext = L("mm");
    def->min = 0;
    def->max = 30;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.));

    def = this->add("neostroke_bead_min_pct", coPercent);
    def->label = L("NS — thinnest printable line");
    def->category = L("Quality");
    def->tooltip = L("The thinnest bead this printer can actually lay down, as a percentage of the nozzle "
        "diameter. A 0.4 nozzle reaches about 0.25, because the material stretches once it is stuck to the "
        "layer below, so 70 % is the measured starting point rather than a guess. NeoStroke never plans a "
        "bead thinner than this: where the shape is too narrow it uses fewer, wider beads instead of "
        "splitting the room into threads that never come out. Only used when the outer wall is set to "
        "NeoStroke.");
    def->sidetext = "% of nozzle";
    def->min = 20;
    def->max = 200;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionPercent(60));

    // NEOTKO_NEOSTROKE_TAG s332 — desapilar los cortes de flujo en Z. Ver NeoStroke.cpp.
    def = this->add("neostroke_layer_jitter", coBool);
    def->label = L("NS — new start point each layer");
    def->category = L("Quality");
    def->tooltip = L("Start each layer from a different point of the shape instead of always from the same "
        "one. NeoStroke plans every layer identically, so the few places where it stops and restarts the "
        "flow land on the exact same spot layer after layer, and the little dent they leave turns into a "
        "channel through the whole part. Rotating the starting point spreads them out, the same way solid "
        "infill rotates its angle. It changes only where printing starts and in what order, never how much "
        "material goes down.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(true));

    def = this->add("neostroke_skate", coBool);
    def->label = L("NS — glide over printed lines");
    def->category = L("Quality");
    def->tooltip = L("Inside an island, move from one NeoStroke path to the next over the lines already printed "
        "on this layer, without extruding and without retracting. If no route over printed material fits the "
        "detour factor, a normal travel is used. This is the opposite intention of Avoid crossing walls: it "
        "looks for printed material instead of avoiding it.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(true));

    def = this->add("neostroke_skate_detour", coFloat);
    def->label = L("NS — glide: longest detour");
    def->category = L("Quality");
    def->tooltip = L("Longest skate allowed, relative to the straight distance between the end of a path and the "
        "start of the next one. 1 = only straight skates; 5 = the skate may be up to five times longer than the "
        "straight jump.");
    def->sidetext = "x";
    def->min = 1;
    def->max = 999;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(5.));

    // NEOTKO_NEOSTROKE_TAG s336 (2_47) — mejoras de camino. s336b, tras el TEST18: giros continuos
    // ENCENDIDO por defecto; `neostroke_offset_lines` retirado (no se vio en plástico). Ver NeoStroke.cpp.
    def = this->add("neostroke_continuous_turns", coBool);
    def->label = L("NS — join line ends (no flow stops)");
    def->category = L("Quality");
    def->tooltip = L("Print the turn between two neighbouring lines of a stroke as a small arc, inside the same "
        "path, instead of stopping the flow and starting again on the next line. Every stop and restart of "
        "the flow can leave a small dent, and a stroke with several lines has one at each turn. Off = the "
        "behaviour of 2.46. Rings always keep one line count, so they stay tidy.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(true));

    def = this->add("neostroke_variable_k", coBool);
    def->label = L("NS — fewer lines where it narrows");
    def->category = L("Quality");
    def->tooltip = L("Let the number of lines change along a stroke: fewer lines where it gets narrow, so no line "
        "goes below the thinnest line the nozzle really prints (NS — thinnest printable line). Off = one line count "
        "for the whole stroke, as in 2.46.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(true));

    def = this->add("wall_transition_length", coPercent);
    def->label = L("Wall transition length");
    def->category = L("Quality");
    def->tooltip = L("When transitioning between different numbers of walls as the part becomes "
        "thinner, a certain amount of space is allotted to split or join the wall segments. "
        "It's expressed as a percentage over nozzle diameter.");
    def->sidetext = "%";
    def->mode = comAdvanced;
    def->min = 0;
    def->set_default_value(new ConfigOptionPercent(100));

    def = this->add("wall_transition_filter_deviation", coPercent);
    def->label = L("Wall transitioning filter margin");
    def->category = L("Quality");
    def->tooltip = L("Prevent transitioning back and forth between one extra wall and one less. This "
        "margin extends the range of extrusion widths which follow to [Minimum wall width "
        "- margin, 2 * Minimum wall width + margin]. Increasing this margin "
        "reduces the number of transitions, which reduces the number of extrusion "
        "starts/stops and travel time. However, large extrusion width variation can lead to "
        "under- or overextrusion problems. "
        "It's expressed as a percentage over nozzle diameter.");
    def->sidetext = "%";
    def->mode = comAdvanced;
    def->min = 0;
    def->set_default_value(new ConfigOptionPercent(25));

    def = this->add("wall_transition_angle", coFloat);
    def->label = L("Wall transitioning threshold angle");
    def->category = L("Quality");
    def->tooltip = L("When to create transitions between even and odd numbers of walls. A wedge shape with"
        " an angle greater than this setting will not have transitions and no walls will be "
        "printed in the center to fill the remaining space. Reducing this setting reduces "
        "the number and length of these center walls, but may leave gaps or overextrude.");
    def->sidetext = "°";	// degrees, don't need translation
    def->mode = comAdvanced;
    def->min = 1.;
    def->max = 59.;
    def->set_default_value(new ConfigOptionFloat(10.));

    def = this->add("wall_distribution_count", coInt);
    def->label = L("Wall distribution count");
    def->category = L("Quality");
    def->tooltip = L("The number of walls, counted from the center, over which the variation needs to be "
        "spread. Lower values mean that the outer walls don't change in width.");
    def->mode = comAdvanced;
    def->min = 1;
    def->set_default_value(new ConfigOptionInt(1));

    def = this->add("min_feature_size", coPercent);
    def->label = L("Minimum feature size");
    def->category = L("Quality");
    def->tooltip = L("Minimum thickness of thin features. Model features that are thinner than this value will not be printed, "
                     "while features thicker than than this value will be widened to the minimum wall width. "
                     "It's expressed as a percentage over nozzle diameter.");
    def->sidetext = "%";
    def->mode = comAdvanced;
    def->min = 0;
    def->set_default_value(new ConfigOptionPercent(25));

    def = this->add("min_length_factor", coFloat);
    def->label = L("Minimum wall length");
    def->category = L("Quality");
    def->tooltip = L("Adjust this value to prevent short, unclosed walls from being printed, which could increase print time. "
    "Higher values remove more and longer walls.\n\n"
    "NOTE: Bottom and top surfaces will not be affected by this value to prevent visual gaps on the outside of the model. "
    "Adjust 'One wall threshold' in the Advanced settings below to adjust the sensitivity of what is considered a top-surface. "
    "'One wall threshold' is only visible if this setting is set above the default value of 0.5, or if single-wall top surfaces is enabled.");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->mode = comAdvanced;
    def->min = 0.0;
    def->max = 25.0;
    def->set_default_value(new ConfigOptionFloat(0.5));

    def = this->add("initial_layer_min_bead_width", coPercent);
    def->label = L("First layer minimum wall width");
    def->category = L("Quality");
    def->tooltip = L("The minimum wall width that should be used for the first layer is recommended to be set "
                     "to the same size as the nozzle. This adjustment is expected to enhance adhesion.");
    def->sidetext = "%";
    def->mode = comAdvanced;
    def->min = 0;
    def->set_default_value(new ConfigOptionPercent(85));

    def = this->add("min_bead_width", coPercent);
    def->label = L("Minimum wall width");
    def->category = L("Quality");
    def->tooltip = L("Width of the wall that will replace thin features (according to the Minimum feature size) "
        "of the model. If the Minimum wall width is thinner than the thickness of the feature,"
        " the wall will become as thick as the feature itself. "
        "It's expressed as a percentage over nozzle diameter.");
    def->sidetext = "%";
    def->mode = comAdvanced;
    def->min = 0;
    def->set_default_value(new ConfigOptionPercent(85));

    // Declare retract values for filament profile, overriding the printer's extruder profile.
    for (const char *opt_key : {
        // floats
        "retraction_length", "z_hop", "z_hop_types", "retract_lift_above", "retract_lift_below", "retract_lift_enforce", "retraction_speed", "deretraction_speed", "retract_restart_extra", "retraction_minimum_travel",
        // BBS: floats
        "wipe_distance",
        // bools
        "retract_when_changing_layer", "wipe",
        // percents
        "retract_before_wipe",
        "long_retractions_when_cut",
        "retraction_distances_when_cut",
        "retract_length_toolchange",
        "retract_restart_extra_toolchange"
        }) {
        auto it_opt = options.find(opt_key);
        assert(it_opt != options.end());
        def = this->add_nullable(std::string("filament_") + opt_key, it_opt->second.type);
        def->label 		= it_opt->second.label;
        def->full_label = it_opt->second.full_label;
        def->tooltip 	= it_opt->second.tooltip;
        def->sidetext   = it_opt->second.sidetext;
        def->enum_keys_map = it_opt->second.enum_keys_map;
        def->enum_labels   = it_opt->second.enum_labels;
        def->enum_values   = it_opt->second.enum_values;
        def->min        = it_opt->second.min;
        def->max        = it_opt->second.max;
        //BBS: shown specific filament retract config because we hide the machine retract into comDevelop mode
        if ((strcmp(opt_key, "retraction_length") == 0) ||
            (strcmp(opt_key, "z_hop") == 0)||
            (strcmp(opt_key, "long_retractions_when_cut") == 0)||
            (strcmp(opt_key, "retraction_distances_when_cut") == 0))
            def->mode       = comSimple;
        else
            def->mode       = comAdvanced;
        switch (def->type) {
        case coFloats   : def->set_default_value(new ConfigOptionFloatsNullable  (static_cast<const ConfigOptionFloats*  >(it_opt->second.default_value.get())->values)); break;
        case coPercents : def->set_default_value(new ConfigOptionPercentsNullable(static_cast<const ConfigOptionPercents*>(it_opt->second.default_value.get())->values)); break;
        case coBools    : def->set_default_value(new ConfigOptionBoolsNullable   (static_cast<const ConfigOptionBools*   >(it_opt->second.default_value.get())->values)); break;
        case coEnums    : def->set_default_value(new ConfigOptionEnumsGenericNullable(static_cast<const ConfigOptionEnumsGeneric*   >(it_opt->second.default_value.get())->values)); break;
        default: assert(false);
        }
    }

    def = this->add("detect_narrow_internal_solid_infill", coBool);
    def->label = L("Detect narrow internal solid infill");
    def->category = L("Strength");
    def->tooltip = L("This option will auto-detect narrow internal solid infill areas. "
                     "If enabled, the concentric pattern will be used for the area to speed up printing. "
                     "Otherwise, the rectilinear pattern will be used by default.");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(true));
}

void PrintConfigDef::init_extruder_option_keys()
{
    // ConfigOptionFloats, ConfigOptionPercents, ConfigOptionBools, ConfigOptionStrings
    m_extruder_option_keys = {
        "nozzle_diameter", "min_layer_height", "max_layer_height", "extruder_offset",
        "retraction_length", "z_hop", "z_hop_types", "z_hop_when_prime", "travel_slope", "retract_lift_above", "retract_lift_below", "retract_lift_enforce", "retraction_speed", "deretraction_speed",
        "retract_before_wipe", "retract_restart_extra", "retraction_minimum_travel", "wipe", "wipe_distance",
        "retract_when_changing_layer", "retract_length_toolchange", "retract_restart_extra_toolchange", "extruder_colour",
        "default_filament_profile","retraction_distances_when_cut","long_retractions_when_cut",
        // Snapmaker: flow-variant
        "nozzle_volume_type"
    };

    m_extruder_retract_keys = {
        "deretraction_speed",
        "long_retractions_when_cut",
        "retract_before_wipe",
        "retract_length_toolchange",
        "retract_lift_above",
        "retract_lift_below",
        "retract_lift_enforce",
        "retract_restart_extra",
        "retract_restart_extra_toolchange",
        "retract_when_changing_layer",
        "retraction_distances_when_cut",
        "retraction_length",
        "retraction_minimum_travel",
        "retraction_speed",
        "travel_slope",
        "wipe",
        "wipe_distance",
        "z_hop",
        "z_hop_types",
        "z_hop_when_prime",
    };
    assert(std::is_sorted(m_extruder_retract_keys.begin(), m_extruder_retract_keys.end()));
}

void PrintConfigDef::init_filament_option_keys()
{
    m_filament_option_keys = {
        "filament_diameter", "min_layer_height", "max_layer_height",
        "retraction_length", "z_hop", "z_hop_types", "retract_lift_above", "retract_lift_below", "retract_lift_enforce", "retraction_speed", "deretraction_speed",
        "retract_before_wipe", "retract_restart_extra", "retraction_minimum_travel", "wipe", "wipe_distance",
        "retract_when_changing_layer", "retract_length_toolchange", "retract_restart_extra_toolchange", "filament_colour",
        "filament_multi_colors", "filament_colour_mode",
        "default_filament_profile","retraction_distances_when_cut","long_retractions_when_cut"/*,"filament_seam_gap"*/
    };

    m_filament_retract_keys = {
        "deretraction_speed",
        "long_retractions_when_cut",
        "retract_before_wipe",
        "retract_length_toolchange",
        "retract_lift_above",
        "retract_lift_below",
        "retract_lift_enforce",
        "retract_restart_extra",
        "retract_restart_extra_toolchange",
        "retract_when_changing_layer",
        "retraction_distances_when_cut",
        "retraction_length",
        "retraction_minimum_travel",
        "retraction_speed",
        "wipe",
        "wipe_distance",
        "z_hop",
        "z_hop_types",
    };
    assert(std::is_sorted(m_filament_retract_keys.begin(), m_filament_retract_keys.end()));
}

void PrintConfigDef::init_sla_params()
{
    ConfigOptionDef* def;

    // SLA Printer settings

    def = this->add("display_width", coFloat);
    //def->label = L("");
    //def->tooltip = L("");
    def->min = 1;
    def->set_default_value(new ConfigOptionFloat(120.));

    def = this->add("display_height", coFloat);
    //def->label = L("");
    //def->tooltip = L("");
    def->min = 1;
    def->set_default_value(new ConfigOptionFloat(68.));

    def = this->add("display_pixels_x", coInt);
    //def->full_label = L("");
    def->label = ("X");
    //def->tooltip = L("");
    def->min = 100;
    def->set_default_value(new ConfigOptionInt(2560));

    def = this->add("display_pixels_y", coInt);
    //def->full_label = L("");
    def->label = ("Y");
    //def->tooltip = L("");
    def->min = 100;
    def->set_default_value(new ConfigOptionInt(1440));

    def = this->add("display_mirror_x", coBool);
    //def->full_label = L("");
    //def->label = L("");
    //def->tooltip = L("");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(true));

    def = this->add("display_mirror_y", coBool);
    //def->full_label = L("");
    //def->label = L("");
    //def->tooltip = L("");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("display_orientation", coEnum);
    //def->label = L("");
    //def->tooltip = L("");
    def->enum_keys_map = &ConfigOptionEnum<SLADisplayOrientation>::get_enum_values();
    def->enum_values.push_back("landscape");
    def->enum_values.push_back("portrait");
    def->enum_labels.push_back(" ");
    def->enum_labels.push_back(" ");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionEnum<SLADisplayOrientation>(sladoPortrait));

    def = this->add("fast_tilt_time", coFloat);
    //def->label = L("");
    //def->full_label = L("");
    //def->tooltip = L("");
    //def->sidetext = "";
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(5.));

    def = this->add("slow_tilt_time", coFloat);
    //def->label = L("");
    //def->full_label = L("");
    //def->tooltip = L("");
    //def->sidetext = "";
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(8.));

    def = this->add("area_fill", coFloat);
    //def->label = L("");
    //def->tooltip = L("");
    //def->sidetext = "";
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(50.));

    def = this->add("relative_correction", coFloats);
    //def->label = L("");
    //def->full_label = L("");
    //def->tooltip = L("");
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats( { 1., 1.} ));

    def = this->add("relative_correction_x", coFloat);
    //def->label = L("");
    //def->full_label = L("");
    //def->tooltip = L("");
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(1.));

    def = this->add("relative_correction_y", coFloat);
    //def->label = L("");
    //def->full_label = L("");
    //def->tooltip = L("");
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(1.));

    def = this->add("relative_correction_z", coFloat);
    //def->label = L("");
    //def->full_label = L("");
    //def->tooltip = L("");
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(1.));

    def = this->add("absolute_correction", coFloat);
    //def->label = L("");
    //def->full_label = L("");
    //def->tooltip = L("");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.0));

    def = this->add("elefant_foot_min_width", coFloat);
    //def->label = L("");
    //def->category = L("");
    //def->tooltip = L("");
    //def->sidetext = "";
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.2));

    def = this->add("gamma_correction", coFloat);
    //def->label = L("");
    //def->full_label = L("");
    //def->tooltip = L("");
    def->min = 0;
    def->max = 1;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(1.0));


    // SLA Material settings.

    def = this->add("material_colour", coString);
    //def->label = L("");
    //def->tooltip = L("");
    def->gui_type = ConfigOptionDef::GUIType::color;
    def->set_default_value(new ConfigOptionString("#29B2B2"));

    def = this->add("material_type", coString);
    //def->label = L("");
    //def->tooltip = L("");
    def->gui_type = ConfigOptionDef::GUIType::f_enum_open;   // TODO: ???
    def->gui_flags = "show_value";
    def->enum_values.push_back("Tough");
    def->enum_values.push_back("Flexible");
    def->enum_values.push_back("Casting");
    def->enum_values.push_back("Dental");
    def->enum_values.push_back("Heat-resistant");
    def->set_default_value(new ConfigOptionString("Tough"));

    def = this->add("initial_layer_height", coFloat);
    //def->label = L("");
    //def->tooltip = L("");
    //def->sidetext = "";
    def->min = 0;
    def->set_default_value(new ConfigOptionFloat(0.3));

    def = this->add("bottle_volume", coFloat);
    //def->label = L("");
    //def->tooltip = L("");
    //def->sidetext = "";
    def->min = 50;
    def->set_default_value(new ConfigOptionFloat(1000.0));

    def = this->add("bottle_weight", coFloat);
    //def->label = L("");
    //def->tooltip = L("");
    //def->sidetext = "";
    def->min = 0;
    def->set_default_value(new ConfigOptionFloat(1.0));

    def = this->add("material_density", coFloat);
    //def->label = L("");
    //def->tooltip = L("");
    //def->sidetext = "";
    def->min = 0;
    def->set_default_value(new ConfigOptionFloat(1.0));

    def = this->add("bottle_cost", coFloat);
    //def->label = L("");
    //def->tooltip = L("");
    //def->sidetext = "";
    def->min = 0;
    def->set_default_value(new ConfigOptionFloat(0.0));

    def = this->add("faded_layers", coInt);
    //def->label = L("");
    //def->tooltip = L("");
    def->min = 3;
    def->max = 20;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(10));

    def = this->add("min_exposure_time", coFloat);
    //def->label = L("");
    //def->tooltip = L("");
    //def->sidetext = "";
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0));

    def = this->add("max_exposure_time", coFloat);
    //def->label = L("");
    //def->tooltip = L("");
    //def->sidetext = "";
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(100));

    def = this->add("exposure_time", coFloat);
    //def->label = L("");
    //def->tooltip = L("");
    //def->sidetext = "";
    def->min = 0;
    def->set_default_value(new ConfigOptionFloat(10));

    def = this->add("min_initial_exposure_time", coFloat);
    //def->label = L("");
    //def->tooltip = L("");
    //def->sidetext = "";
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0));

    def = this->add("max_initial_exposure_time", coFloat);
    //def->label = L("");
    //def->tooltip = L("");
    //def->sidetext = "";
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(150));

    def = this->add("initial_exposure_time", coFloat);
    //def->label = L("");
    //def->tooltip = L("");
    //def->sidetext = "";
    def->min = 0;
    def->set_default_value(new ConfigOptionFloat(15));

    def = this->add("material_correction", coFloats);
    //def->full_label = L("");
    //def->tooltip = L("");
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloats( { 1., 1., 1. } ));

    def = this->add("material_correction_x", coFloat);
    //def->full_label = L("");
    //def->tooltip = L("");
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(1.));

    def = this->add("material_correction_y", coFloat);
    //def->full_label = L("");
    //def->tooltip = L("");
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(1.));

    def = this->add("material_correction_z", coFloat);
    //def->full_label = L("");
    //def->tooltip = L("");
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(1.));

    def = this->add("material_vendor", coString);
    //def->label = L("");
    //def->tooltip = L("");
    def->set_default_value(new ConfigOptionString());
    def->cli = ConfigOptionDef::nocli;

    def = this->add("default_sla_material_profile", coString);
    //def->label = L("");
    //def->tooltip = L("");
    def->set_default_value(new ConfigOptionString());
    def->cli = ConfigOptionDef::nocli;

    def = this->add("sla_material_settings_id", coString);
    //def->label = L("");
    //def->tooltip = L("");
    def->set_default_value(new ConfigOptionString());
    def->cli = ConfigOptionDef::nocli;

    def = this->add("default_sla_print_profile", coString);
    //def->label = L("");
    //def->tooltip = L("");
    def->set_default_value(new ConfigOptionString());
    def->cli = ConfigOptionDef::nocli;

    def = this->add("sla_print_settings_id", coString);
    //def->label = L("");
    //def->tooltip = L("");
    def->set_default_value(new ConfigOptionString());
    def->cli = ConfigOptionDef::nocli;

    def = this->add("supports_enable", coBool);
    //def->label = L("");
    //def->category = L("");
    //def->tooltip = L("");
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionBool(true));

    def = this->add("support_head_front_diameter", coFloat);
    //def->label = L("");
    //def->category = L("");
    //def->tooltip = L("");
    //def->sidetext = "";
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.4));

    def = this->add("support_head_penetration", coFloat);
    //def->label = L("");
    //def->category = L("");
    //def->tooltip = L("");
    //def->sidetext = "";
    def->mode = comAdvanced;
    def->min = 0;
    def->set_default_value(new ConfigOptionFloat(0.2));

    def = this->add("support_head_width", coFloat);
    //def->label = L("");
    //def->category = L("");
    //def->tooltip = L("");
    //def->sidetext = "";
    def->min = 0;
    def->max = 20;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(1.0));

    def = this->add("support_pillar_diameter", coFloat);
    //def->label = L("");
    //def->category = L("");
    //def->tooltip = L("");
    //def->sidetext = "";
    def->min = 0;
    def->max = 15;
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionFloat(1.0));

    def = this->add("support_small_pillar_diameter_percent", coPercent);
    //def->label = L("");
    //def->category = L("");
    //def->tooltip = L("");
    //def->sidetext = "";
    def->min = 1;
    def->max = 100;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionPercent(50));

    def = this->add("support_max_bridges_on_pillar", coInt);
    //def->label = L("");
    //def->tooltip = L("");
    def->min = 0;
    def->max = 50;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionInt(3));

    def = this->add("support_pillar_connection_mode", coEnum);
    //def->label = L("");
    //def->tooltip = L("");
    def->enum_keys_map = &ConfigOptionEnum<SLAPillarConnectionMode>::get_enum_values();
    def->enum_values.push_back("zigzag");
    def->enum_values.push_back("cross");
    def->enum_values.push_back("dynamic");
    def->enum_labels.push_back(" ");
    def->enum_labels.push_back(" ");
    def->enum_labels.push_back(" ");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionEnum<SLAPillarConnectionMode>(slapcmDynamic));

    def = this->add("support_buildplate_only", coBool);
    //def->label = L("");
    //def->category = L("");
    //def->tooltip = L("");
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("support_pillar_widening_factor", coFloat);
    //def->label = L("");
    //def->category = L("");
    //def->tooltip = L("");
    def->min = 0;
    def->max = 1;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.0));

    def = this->add("support_base_diameter", coFloat);
    //def->label = L("");
    //def->category = L("");
    //def->tooltip = L("");
    //def->sidetext = "";
    def->min = 0;
    def->max = 30;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(4.0));

    def = this->add("support_base_height", coFloat);
    //def->label = L("");
    //def->category = L("");
    //def->tooltip = L("");
    //def->sidetext = "";
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(1.0));

    def = this->add("support_base_safety_distance", coFloat);
    //def->label = L("");
    //def->category = L("");
    //def->tooltip = L("");
    //def->sidetext = "";
    def->min = 0;
    def->max = 10;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(1));

    def = this->add("support_critical_angle", coFloat);
    //def->label = L("");
    //def->category = L("");
    //def->tooltip = L("");
    //def->sidetext = "";
    def->min = 0;
    def->max = 90;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(45));

    def = this->add("support_max_bridge_length", coFloat);
    //def->label = L("");
    //def->category = L("");
    //def->tooltip = L("");
    //def->sidetext = "";
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(15.0));

    def = this->add("support_max_pillar_link_distance", coFloat);
    //def->label = L("");
    //def->category = L("");
    //def->tooltip = L("");
    //def->sidetext = "";
    def->min = 0;   // 0 means no linking
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(10.0));

    def = this->add("support_object_elevation", coFloat);
    //def->label = L("");
    //def->category = L("");
    //def->tooltip = L("");
    //def->sidetext = "";
    def->min = 0;
    def->max = 150; // This is the max height of print on SL1
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(5.0));

    def = this->add("support_points_density_relative", coInt);
    //def->label = L("");
    //def->category = L("");
    //def->tooltip = L("");
    //def->sidetext = "";
    def->min = 0;
    def->set_default_value(new ConfigOptionInt(100));

    def = this->add("support_points_minimal_distance", coFloat);
    //def->label = L("");
    //def->category = L("");
    //def->tooltip = L("");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min = 0;
    def->set_default_value(new ConfigOptionFloat(1.));

    def = this->add("pad_enable", coBool);
    //def->label = L("");
    //def->category = L("");
    //def->tooltip = L("");
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionBool(true));

    def = this->add("pad_wall_thickness", coFloat);
    //def->label = L("");
    //def->category = L("");
    //def->tooltip = L("");
    //def->sidetext = "";
    def->min = 0;
    def->max = 30;
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionFloat(2.0));

    def = this->add("pad_wall_height", coFloat);
    //def->label = L("");
    //def->tooltip = L("");
    //def->category = L("");
    //def->sidetext = "";
    def->min = 0;
    def->max = 30;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.));

    def = this->add("pad_brim_size", coFloat);
    //def->label = L("");
    //def->tooltip = L("");
    //def->category = L("");
    //def->sidetext = "";
    def->min = 0;
    def->max = 30;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(1.6));

    def = this->add("pad_max_merge_distance", coFloat);
    //def->label = L("");
    //def->category = L("");
    //def->tooltip = L("");
    //def->sidetext = "";
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(50.0));

    def = this->add("pad_wall_slope", coFloat);
    //def->label = L("");
    //def->category = L("");
    //def->tooltip = L("");
    //def->sidetext = "";
    def->min = 45;
    def->max = 90;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(90.0));

    def = this->add("pad_around_object", coBool);
    //def->label = L("");
    //def->category = L("");
    //def->tooltip = L("");
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("pad_around_object_everywhere", coBool);
    //def->label = L("");
    //def->category = L("");
    //def->tooltip = L("");
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("pad_object_gap", coFloat);
    //def->label = L("");
    //def->category = L("");
    //def->tooltip = L("");
    //def->sidetext = "";
    def->min = 0;
    def->max = 10;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(1));

    def = this->add("pad_object_connector_stride", coFloat);
    //def->label = L("");
    //def->category = L("");
    //def->tooltip = L("");
    //def->sidetext = "";
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(10));

    def = this->add("pad_object_connector_width", coFloat);
    //def->label = L("");
    //def->category = L("");
    //def->tooltip = L("");
    //def->sidetext = "";
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.5));

    def = this->add("pad_object_connector_penetration", coFloat);
    //def->label = L("");
    //def->category = L("");
    //def->tooltip = L("");
    //def->sidetext = "";
    def->min = 0;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.3));

    def = this->add("hollowing_enable", coBool);
    //def->label = L("");
    //def->category = L("");
    //def->tooltip = L("");
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("hollowing_min_thickness", coFloat);
    //def->label = L("");
    //def->category = L("");
    //def->tooltip = L("");
    //def->sidetext = "";
    def->min = 1;
    def->max = 10;
    def->mode = comSimple;
    def->set_default_value(new ConfigOptionFloat(3.));

    def = this->add("hollowing_quality", coFloat);
    //def->label = L("");
    //def->category = L("");
    //def->tooltip = L("");
    def->min = 0;
    def->max = 1;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(0.5));

    def = this->add("hollowing_closing_distance", coFloat);
    //def->label = L("");
    //def->category = L("");
    //def->tooltip = L("");
    def->sidetext = "mm";	// milimeters, don't need translation
    def->min = 0;
    def->max = 10;
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionFloat(2.0));

    def = this->add("material_print_speed", coEnum);
    //def->label = L("");
    //def->tooltip = L("");
    def->enum_keys_map = &ConfigOptionEnum<SLAMaterialSpeed>::get_enum_values();
    def->enum_values.push_back("slow");
    def->enum_values.push_back("fast");
    def->enum_labels.push_back(" ");
    def->enum_labels.push_back(" ");
    def->mode = comAdvanced;
    def->set_default_value(new ConfigOptionEnum<SLAMaterialSpeed>(slamsFast));
}

// ==== Snapmaker: flow-variant support ============================================================

const ConfigOptionStrings* strings_option(const ConfigBase& config, const char* key)
{
    const ConfigOption* opt = config.option(key);
    if (opt == nullptr || opt->type() != coStrings)
        return nullptr;

    return static_cast<const ConfigOptionStrings*>(opt);
}

const ConfigOptionInts* ints_option(const ConfigBase& config, const char* key)
{
    const ConfigOption* opt = config.option(key);
    if (opt == nullptr || opt->type() != coInts)
        return nullptr;

    return static_cast<const ConfigOptionInts*>(opt);
}

const ConfigOptionEnumsGeneric* enums_option(const ConfigBase& config, const char* key)
{
    const ConfigOption* opt = config.option(key);
    if (opt == nullptr || opt->type() != coEnums)
        return nullptr;

    return static_cast<const ConfigOptionEnumsGeneric*>(opt);
}

const char* to_string(FilamentVolumeType type)
{
    const t_config_enum_names &names = ConfigOptionEnum<FilamentVolumeType>::get_enum_names();
    if (int(type) < 0 || int(type) >= int(names.size()))
        return FLOW_MODE_STANDARD;
    return names[int(type)].c_str();
}

FilamentVolumeType filament_volume_type_from_string(const std::string &str)
{
    FilamentVolumeType type = fvtStandard;
    ConfigOptionEnum<FilamentVolumeType>::from_string(str, type);
    return type;
}

size_t flow_variant_index(const std::vector<std::string> &flow_support, const std::string &mode)
{
    if (mode.empty())
        return 0;

    auto it = std::find(flow_support.begin(), flow_support.end(), mode);
    return it == flow_support.end() ? 0 : size_t(it - flow_support.begin());
}

const char* flow_support_key(ConfigFlowDomain domain)
{
    switch (domain) {
    case ConfigFlowDomain::Filament:
        return "filament_flow_support";
    case ConfigFlowDomain::Process:
        return "process_flow_support";
    default:
        return "printer_flow_support";
    }
}

const std::vector<std::string>& filament_flow_variant_options()
{
    static const std::vector<std::string> options {
        "filament_flow_ratio",
        "enable_pressure_advance",
        "pressure_advance",
        "nozzle_temperature_initial_layer",
        "nozzle_temperature",
        "filament_max_volumetric_speed",
        "fan_min_speed",
        "fan_max_speed",
        "additional_cooling_fan_speed",
        "filament_retraction_length",
        "filament_retraction_speed",
        "filament_deretraction_speed",
        "filament_z_hop_types",
        "filament_wipe_distance",
        "filament_retract_length_toolchange",
        "filament_multitool_ramming",
        "filament_multitool_ramming_volume",
        "filament_multitool_ramming_flow",
        "filament_minimal_purge_on_wipe_tower",
    };
    return options;
}

bool is_filament_flow_variant_option(const std::string &key)
{
    const auto &options = filament_flow_variant_options();
    return std::find(options.begin(), options.end(), key) != options.end();
}

const std::vector<std::string>& process_flow_variant_options()
{
    // Keys whose values are arrayed per declared flow variant (standard / high_flow / ...).
    // Effective value is resolved at read time via ConfigFlowDomain::Process.
    // Ordered by logical group: speed, acceleration, jerk, volumetric-flow shaping.
    // NOTE: keep in sync with the vector-typed defs in this file (coFloats / coFloatsOrPercents /
    // coBools / coPercents / coInts). Once a key's reads/writes are migrated to
    // get_value_at / process_flow_value, list it here.
    static const std::vector<std::string> options {
        // ---- speed (region / object / gcode / print) ----
        "outer_wall_speed",
        "inner_wall_speed",
        "sparse_infill_speed",
        "internal_solid_infill_speed",
        "top_surface_speed",
        "gap_infill_speed",
        "bridge_speed",
        "internal_bridge_speed",
        "ironing_speed",
        "small_perimeter_speed",
        "small_perimeter_threshold",
        "support_speed",
        "support_interface_speed",
        "initial_layer_speed",
        "initial_layer_infill_speed",
        "initial_layer_travel_speed",
        "travel_speed",
        "slow_down_layers",
        "overhang_1_4_speed",
        "overhang_2_4_speed",
        "overhang_3_4_speed",
        "overhang_4_4_speed",
        "enable_overhang_speed",
        "slowdown_for_curled_perimeters",
        // ---- acceleration ----
        "default_acceleration",
        "outer_wall_acceleration",
        "inner_wall_acceleration",
        "top_surface_acceleration",
        "initial_layer_acceleration",
        "bridge_acceleration",
        "travel_acceleration",
        "sparse_infill_acceleration",
        "internal_solid_infill_acceleration",
        "accel_to_decel_enable",
        "accel_to_decel_factor",
        // ---- jerk / junction deviation ----
        "default_jerk",
        "outer_wall_jerk",
        "inner_wall_jerk",
        "infill_jerk",
        "top_surface_jerk",
        "initial_layer_jerk",
        "travel_jerk",
        "default_junction_deviation",
        // ---- volumetric flow shaping (pressure equalizer) ----
        "max_volumetric_extrusion_rate_slope",
        "max_volumetric_extrusion_rate_slope_segment_length",
        "extrusion_rate_smoothing_external_perimeter_only",
    };
    return options;
}

bool is_process_flow_variant_option(const std::string &key)
{
    const auto &options = process_flow_variant_options();
    return std::find(options.begin(), options.end(), key) != options.end();
}

const std::vector<std::string>& machine_flow_variant_options()
{
    static const std::vector<std::string> options {};
    return options;
}

bool is_machine_flow_variant_option(const std::string &key)
{
    const auto &options = machine_flow_variant_options();
    return std::find(options.begin(), options.end(), key) != options.end();
}

size_t get_config_idx(const ConfigBase &config, ConfigFlowDomain domain, unsigned int filament_id)
{
    const ConfigOptionEnumsGeneric* volume_types = enums_option(config, "filament_volume_type");
    const ConfigOptionStrings*      flow_support = strings_option(config, flow_support_key(domain));

    switch (domain) {
    case ConfigFlowDomain::Process:
    case ConfigFlowDomain::Printer: {
        if (volume_types == nullptr || volume_types->values.empty() || flow_support == nullptr)
            return 0;

        const FilamentVolumeType volume_type = filament_id < volume_types->values.size()
            ? FilamentVolumeType(volume_types->values[filament_id])
            : fvtStandard;
        const std::string flow_type = to_string(volume_type);
        return flow_variant_index(flow_support->values, flow_type);
    }
    case ConfigFlowDomain::Filament: {
        const ConfigOptionInts* step_sizes = ints_option(config, "filament_flow_step_size");
        if (step_sizes == nullptr || step_sizes->values.empty())
            return filament_id;

        auto step_size_of = [step_sizes](size_t filament_idx) -> size_t {
            if (filament_idx >= step_sizes->values.size())
                return 1;
            return size_t(std::max(1, step_sizes->values[filament_idx]));
        };

        size_t segment_start = 0;
        for (size_t i = 0; i < filament_id; ++i)
            segment_start += step_size_of(i);

        if (volume_types == nullptr || volume_types->values.empty() || flow_support == nullptr)
            return segment_start;

        const FilamentVolumeType volume_type = filament_id < volume_types->values.size()
            ? FilamentVolumeType(volume_types->values[filament_id])
            : fvtStandard;
        const std::string flow_type    = to_string(volume_type);
        const size_t      segment_size = step_size_of(filament_id);
        const auto&       declarations = flow_support->values;
        for (size_t pos = 0; pos < segment_size && segment_start + pos < declarations.size(); ++pos) {
            if (declarations[segment_start + pos] == flow_type)
                return segment_start + pos;
        }

        // The flow type is not declared by this filament -> its standard (first) value.
        return segment_start;
    }
    } // switch

    return 0;
}

// ==== end Snapmaker: flow-variant support ========================================================

void PrintConfigDef::handle_legacy(t_config_option_key &opt_key, std::string &value)
{
    //BBS: handle legacy options
    if (opt_key == "enable_wipe_tower") {
        opt_key = "enable_prime_tower";
    } else if (opt_key == "wipe_tower_width") {
        opt_key = "prime_tower_width";
    } else if (opt_key == "wiping_volume") {
        opt_key = "prime_volume";
    }
    else if (opt_key == "wipe_tower_brim_width") {
        opt_key = "prime_tower_brim_width";
    } else if (opt_key == "tool_change_gcode") {
        opt_key = "change_filament_gcode";
    } else if (opt_key == "bridge_fan_speed") {
        opt_key = "overhang_fan_speed";
    } else if (opt_key == "infill_extruder") {
        opt_key = "sparse_infill_filament";
    }else if (opt_key == "solid_infill_extruder") {
        opt_key = "solid_infill_filament";
    }else if (opt_key == "perimeter_extruder") {
        opt_key = "wall_filament";
    }else if(opt_key == "wipe_tower_extruder") {
        opt_key = "wipe_tower_filament";
    }else if (opt_key == "support_material_extruder") {
        opt_key = "support_filament";
    } else if (opt_key == "support_material_interface_extruder") {
        opt_key = "support_interface_filament";
    } else if (opt_key == "support_material_angle") {
        opt_key = "support_angle";
    } else if (opt_key == "support_material_enforce_layers") {
        opt_key = "enforce_support_layers";
    } else if ((opt_key == "initial_layer_print_height"   ||
                opt_key == "initial_layer_speed"          ||
                opt_key == "internal_solid_infill_speed"  ||
                opt_key == "top_surface_speed"            ||
                opt_key == "support_interface_speed"      ||
                opt_key == "outer_wall_speed"             ||
                opt_key == "support_object_xy_distance")     && value.find("%") != std::string::npos) {
        //BBS: this is old profile in which value is expressed as percentage.
        //But now these key-value must be absolute value.
        //Reset to default value by erasing these key to avoid parsing error.
        opt_key = "";
    } else if (opt_key == "inherits_cummulative") {
        opt_key = "inherits_group";
    } else if (opt_key == "compatible_printers_condition_cummulative") {
        opt_key = "compatible_machine_expression_group";
    } else if (opt_key == "compatible_prints_condition_cummulative") {
        opt_key = "compatible_process_expression_group";
    } else if (opt_key == "cooling") {
        opt_key = "slow_down_for_layer_cooling";
    } else if (opt_key == "timelapse_no_toolhead") {
        opt_key = "timelapse_type";
    } else if (opt_key == "timelapse_type" && value == "2") {
        // old file "0" is None, "2" is Traditional
        // new file "0" is Traditional, erase "2"
        value = "0";
    } else if (opt_key == "support_type" && value == "normal") {
        value = "normal(manual)";
    } else if (opt_key == "support_type" && value == "tree") {
        value = "tree(manual)";
    } else if (opt_key == "support_type" && value == "hybrid(auto)") {
        value = "tree(auto)";
    } else if (opt_key == "support_base_pattern" && value == "none") {
        value = "hollow";
    } else if (opt_key == "different_settings_to_system") {
        std::string copy_value = value;
        copy_value.erase(std::remove(copy_value.begin(), copy_value.end(), '\"'), copy_value.end()); // remove '"' in string
        std::set<std::string> split_keys = SplitStringAndRemoveDuplicateElement(copy_value, ";");
        for (std::string split_key : split_keys) {
            std::string copy_key = split_key, copy_value = "";
            handle_legacy(copy_key, copy_value);
            if (copy_key != split_key) {
                ReplaceString(value, split_key, copy_key);
            }
        }
    } else if (opt_key == "overhang_fan_threshold" && value == "5%") {
        value = "10%";
    }else if( opt_key == "wall_infill_order" ) {
        if (value == "inner wall/outer wall/infill" || value == "infill/inner wall/outer wall") {
            opt_key = "wall_sequence";
            value = "inner wall/outer wall";
        } else if (value == "outer wall/inner wall/infill" || value == "infill/outer wall/inner wall") {
            opt_key = "wall_sequence";
            value = "outer wall/inner wall";
        } else if (value == "inner-outer-inner wall/infill") {
            opt_key = "wall_sequence";
            value = "inner-outer-inner wall";
        } else {
            opt_key = "wall_sequence";
        }
    }
    else if(opt_key == "ensure_vertical_shell_thickness") {
        if(value == "1") {
            value = "ensure_all";
        }
        else if (value == "0"){
            value = "ensure_moderate";
        }
    } else if (opt_key == "rotate_solid_infill_direction") {
        opt_key = "solid_infill_rotate_template";
        if (value == "1") {
            value = "0,90";
        } else if (value == "0") {
            value = "0";
        }
    } else if (opt_key == "sparse_infill_anchor") {
        opt_key = "infill_anchor";
    } else if (opt_key == "sparse_infill_anchor_max") {
        opt_key = "infill_anchor_max";
    } else if (opt_key == "chamber_temperatures") {
        opt_key = "chamber_temperature";
    } else if (opt_key == "thumbnail_size") {
        opt_key = "thumbnails";
    } else if (opt_key == "top_one_wall_type" && value != "none") {
        opt_key = "only_one_wall_top";
        value = "1";
    } else if (opt_key == "initial_layer_flow_ratio") {
        opt_key = "bottom_solid_infill_flow_ratio";
    } else if (opt_key == "ironing_direction") {
        opt_key = "ironing_angle";
    } else if (opt_key == "counterbole_hole_bridging") {
        opt_key = "counterbore_hole_bridging";
    } else if (opt_key == "draft_shield" && value == "limited") {
        value = "disabled";
    } else if ((opt_key == "sparse_infill_pattern"         ||
                opt_key == "top_surface_pattern"           ||
                opt_key == "bottom_surface_pattern"        ||
                opt_key == "internal_solid_infill_pattern" ||
                opt_key == "ironing_pattern"               ||
                opt_key == "support_ironing_pattern") && value == "zig-zag") {
        value = "rectilinear";
    }

    // Ignore the following obsolete configuration keys:
    static std::set<std::string> ignore = {
        "acceleration", "scale", "rotate", "duplicate", "duplicate_grid",
        "bed_size",
        "print_center", "g0", "wipe_tower_per_color_wipe", 
        "support_sharp_tails","support_remove_small_overhangs", "support_with_sheath",
        "tree_support_collision_resolution", "tree_support_with_infill",
        "max_volumetric_speed", "max_print_speed",
        "support_closing_radius",
        "remove_freq_sweep", "remove_bed_leveling", "remove_extrusion_calibration",
        "support_transition_line_width", "support_transition_speed", "bed_temperature", "bed_temperature_initial_layer",
        "can_switch_nozzle_type", "can_add_auxiliary_fan", "extra_flush_volume", "spaghetti_detector", "adaptive_layer_height",
        "z_hop_type", "z_lift_type", "bed_temperature_difference","long_retraction_when_cut",
        "retraction_distance_when_cut",
        "extruder_type",
        "internal_bridge_support_thickness","extruder_clearance_max_radius", "top_area_threshold", "reduce_wall_solid_infill","filament_load_time","filament_unload_time",
        "smooth_coefficient", "overhang_totally_speed", "silent_mode",
    };

    if (ignore.find(opt_key) != ignore.end()) {
        opt_key = "";
        return;
    }

    if (! print_config_def.has(opt_key)) {
        opt_key = "";
        return;
    }
}

// Called after a config is loaded as a whole.
// Perform composite conversions, for example merging multiple keys into one key.
// Don't convert single options here, implement such conversion in PrintConfigDef::handle_legacy() instead.
// NEOTKO_COLORSTITCH_TAG — s316 fase B. Declaración adelantada para no arrastrar ColorStitch.hpp
// (pesado, con plantillas) a PrintConfig.cpp. Debe coincidir con la de ColorStitch.hpp.
// s317: firma con `sp_mm` (la config de un objeto necesita el paso del proyecto). -1 = de la propia cfg.
namespace ColorStitchLegacyMigration { bool migrate_config(DynamicPrintConfig& cfg, double sp_mm); }

void PrintConfigDef::handle_legacy_composite(DynamicPrintConfig &config)
{
    // NEOTKO_COLORSTITCH_TAG — s316 fase B: retirada del legacy de ColorStitch en TODA config que
    // se carga (presets, .ini, proyecto 3mf). Ver ColorStitchLegacyMigration (ColorStitch.hpp).
    ColorStitchLegacyMigration::migrate_config(config, -1.0);

    if (config.has("thumbnails")) {
        std::string extention;
        if (config.has("thumbnails_format")) {
            if (const ConfigOptionDef* opt = config.def()->get("thumbnails_format")) {
                extention = opt->enum_values.at(config.option("thumbnails_format")->getInt());
            }
        }

        std::string thumbnails_str = config.opt_string("thumbnails");
        auto [thumbnails_list, errors] = GCodeThumbnails::make_and_check_thumbnail_list(thumbnails_str, extention);

        if (errors != enum_bitmask<ThumbnailError>()) {
            std::string error_str = "\n" + Slic3r::format("Invalid value provided for parameter %1%: %2%", "thumbnails", thumbnails_str);
            error_str += GCodeThumbnails::get_error_string(errors);
            throw BadOptionValueException(error_str);
        }

        if (!thumbnails_list.empty()) {
            const auto& extentions = ConfigOptionEnum<GCodeThumbnailsFormat>::get_enum_names();
            thumbnails_str.clear();
            for (const auto& [ext, size] : thumbnails_list)
                thumbnails_str += Slic3r::format("%1%x%2%/%3%, ", size.x(), size.y(), extentions[int(ext)]);
            thumbnails_str.resize(thumbnails_str.length() - 2);

            config.set_key_value("thumbnails", new ConfigOptionString(thumbnails_str));
        }
    }

    if (config.has("wiping_volumes_matrix") && !config.has("wiping_volumes_use_custom_matrix")) {
        // This is apparently some pre-2.7.3 config, where the wiping_volumes_matrix was always used.
        // The 2.7.3 introduced an option to use defaults derived from config. In case the matrix
        // contains only default values, switch it to default behaviour. The default values
        // were zeros on the diagonal and 140 otherwise.
        std::vector<double> matrix = config.opt<ConfigOptionFloats>("wiping_volumes_matrix")->values;
        int num_of_extruders = int(std::sqrt(matrix.size()) + 0.5);
        int i = -1;
        bool custom = false;
        for (int j = 0; j < int(matrix.size()); ++j) {
            if (j % num_of_extruders == 0)
                ++i;
            if (i != j % num_of_extruders && !is_approx(matrix[j], 140.)) {
                custom = true;
                break;
            }
        }
        config.set_key_value("wiping_volumes_use_custom_matrix", new ConfigOptionBool(custom));
    }
}

const PrintConfigDef print_config_def;

DynamicPrintConfig DynamicPrintConfig::full_print_config()
{
	return DynamicPrintConfig((const PrintRegionConfig&)FullPrintConfig::defaults());
}

DynamicPrintConfig::DynamicPrintConfig(const StaticPrintConfig& rhs) : DynamicConfig(rhs, rhs.keys_ref())
{
}

DynamicPrintConfig* DynamicPrintConfig::new_from_defaults_keys(const std::vector<std::string> &keys)
{
    auto *out = new DynamicPrintConfig();
    out->apply_only(FullPrintConfig::defaults(), keys);
    return out;
}

double min_object_distance(const ConfigBase &cfg)
{
    const ConfigOptionEnum<PrinterTechnology> *opt_printer_technology = cfg.option<ConfigOptionEnum<PrinterTechnology>>("printer_technology");
    auto printer_technology = opt_printer_technology ? opt_printer_technology->value : ptUnknown;

    double ret = 0.;

    if (printer_technology == ptSLA)
        ret = 6.;
    else {
        //BBS: duplicate_distance seam to be useless
        constexpr double duplicate_distance = 6.;
        auto ecr_opt = cfg.option<ConfigOptionFloat>("extruder_clearance_radius");
        auto co_opt  = cfg.option<ConfigOptionEnum<PrintSequence>>("print_sequence");

        if (!ecr_opt || !co_opt)
            ret = 0.;
        else {
            // min object distance is max(duplicate_distance, clearance_radius)
            ret = ((co_opt->value == PrintSequence::ByObject) && ecr_opt->value > duplicate_distance) ?
                      ecr_opt->value : duplicate_distance;
        }
    }

    return ret;
}

void DynamicPrintConfig::normalize_fdm(int used_filaments)
{
    if (this->has("extruder")) {
        int extruder = this->option("extruder")->getInt();
        this->erase("extruder");
        if (extruder != 0) {
            if (!this->has("sparse_infill_filament"))
                this->option("sparse_infill_filament", true)->setInt(extruder);
            if (!this->has("wall_filament"))
                this->option("wall_filament", true)->setInt(extruder);
            // Don't propagate the current extruder to support.
            // For non-soluble supports, the default "0" extruder means to use the active extruder,
            // for soluble supports one certainly does not want to set the extruder to non-soluble.
            // if (!this->has("support_filament"))
            //     this->option("support_filament", true)->setInt(extruder);
            // if (!this->has("support_interface_filament"))
            //     this->option("support_interface_filament", true)->setInt(extruder);
        }
    }

    if (this->has("wipe_tower_filament")) {
        // If invalid, replace with 0.
        int extruder      = this->opt<ConfigOptionInt>("wipe_tower_filament")->value;
        int num_extruders = this->opt<ConfigOptionFloats>("nozzle_diameter")->size();
        if (extruder < 0 || extruder > num_extruders)
            this->option("wipe_tower_filament")->setInt(0);
    }

    if (!this->has("solid_infill_filament") && this->has("sparse_infill_filament"))
        this->option("solid_infill_filament", true)->setInt(this->option("sparse_infill_filament")->getInt());

    if (this->has("spiral_mode") && this->opt<ConfigOptionBool>("spiral_mode", true)->value) {
        {
            // this should be actually done only on the spiral layers instead of all
            auto* opt = this->opt<ConfigOptionBools>("retract_when_changing_layer", true);
            opt->values.assign(opt->values.size(), false);  // set all values to false
            // Disable retract on layer change also for filament overrides.
            auto* opt_n = this->opt<ConfigOptionBoolsNullable>("filament_retract_when_changing_layer", true);
            opt_n->values.assign(opt_n->values.size(), false);  // Set all values to false.
        }
        {
            this->opt<ConfigOptionInt>("wall_loops", true)->value       = 1;
            this->opt<ConfigOptionBool>("alternate_extra_wall", true)->value = false;
            this->opt<ConfigOptionInt>("top_shell_layers", true)->value = 0;
            this->opt<ConfigOptionPercent>("sparse_infill_density", true)->value = 0;
        }
    }

    if (auto *opt_gcode_resolution = this->opt<ConfigOptionFloat>("resolution", false); opt_gcode_resolution)
        // Resolution will be above 1um.
        opt_gcode_resolution->value = std::max(opt_gcode_resolution->value, 0.001);

    // BBS
    ConfigOptionBool* ept_opt = this->option<ConfigOptionBool>("enable_prime_tower");
    if (used_filaments > 0 && ept_opt != nullptr) {
        ConfigOptionBool* islh_opt = this->option<ConfigOptionBool>("independent_support_layer_height", true);
        //ConfigOptionBool* alh_opt = this->option<ConfigOptionBool>("adaptive_layer_height");
        ConfigOptionEnum<PrintSequence>* ps_opt = this->option<ConfigOptionEnum<PrintSequence>>("print_sequence");

        ConfigOptionEnum<TimelapseType>* timelapse_opt = this->option<ConfigOptionEnum<TimelapseType>>("timelapse_type");
        bool is_smooth_timelapse = timelapse_opt != nullptr && timelapse_opt->value == TimelapseType::tlSmooth;
        if (!is_smooth_timelapse && (used_filaments == 1 || ps_opt->value == PrintSequence::ByObject)) {
            ept_opt->value = false;
        }

        if (ept_opt->value) {
            if (islh_opt)
                islh_opt->value = false;
            //if (alh_opt)
            //    alh_opt->value = false;
        }
        /* BBS: MusangKing - not sure if this is still valid, just comment it out cause "Independent support layer height" is re-opened.
        else {
            if (islh_opt)
                islh_opt->value = true;
        }
        */
    }
}

//BBS:divide normalize_fdm to 2 steps and call them one by one in Print::Apply
void DynamicPrintConfig::normalize_fdm_1()
{
    if (this->has("extruder")) {
        int extruder = this->option("extruder")->getInt();
        this->erase("extruder");
        if (extruder != 0) {
            if (!this->has("sparse_infill_filament"))
                this->option("sparse_infill_filament", true)->setInt(extruder);
            if (!this->has("wall_filament"))
                this->option("wall_filament", true)->setInt(extruder);
            // Don't propagate the current extruder to support.
            // For non-soluble supports, the default "0" extruder means to use the active extruder,
            // for soluble supports one certainly does not want to set the extruder to non-soluble.
            // if (!this->has("support_filament"))
            //     this->option("support_filament", true)->setInt(extruder);
            // if (!this->has("support_interface_filament"))
            //     this->option("support_interface_filament", true)->setInt(extruder);
        }
    }

    if (!this->has("solid_infill_filament") && this->has("sparse_infill_filament"))
        this->option("solid_infill_filament", true)->setInt(this->option("sparse_infill_filament")->getInt());

    if (this->has("spiral_mode") && this->opt<ConfigOptionBool>("spiral_mode", true)->value) {
        {
            // this should be actually done only on the spiral layers instead of all
            auto* opt = this->opt<ConfigOptionBools>("retract_when_changing_layer", true);
            opt->values.assign(opt->values.size(), false);  // set all values to false
            // Disable retract on layer change also for filament overrides.
            auto* opt_n = this->opt<ConfigOptionBoolsNullable>("filament_retract_when_changing_layer", true);
            opt_n->values.assign(opt_n->values.size(), false);  // Set all values to false.
        }
        {
            this->opt<ConfigOptionInt>("wall_loops", true)->value       = 1;
            this->opt<ConfigOptionBool>("alternate_extra_wall", true)->value = false;
            this->opt<ConfigOptionInt>("top_shell_layers", true)->value = 0;
            this->opt<ConfigOptionPercent>("sparse_infill_density", true)->value = 0;
        }
    }

    if (auto *opt_gcode_resolution = this->opt<ConfigOptionFloat>("resolution", false); opt_gcode_resolution)
        // Resolution will be above 1um.
        opt_gcode_resolution->value = std::max(opt_gcode_resolution->value, 0.001);

    return;
}

t_config_option_keys DynamicPrintConfig::normalize_fdm_2(int num_objects, int used_filaments)
{
    t_config_option_keys changed_keys;
    ConfigOptionBool* ept_opt = this->option<ConfigOptionBool>("enable_prime_tower");
    if (used_filaments > 0 && ept_opt != nullptr) {
        ConfigOptionBool* islh_opt = this->option<ConfigOptionBool>("independent_support_layer_height", true);
        //ConfigOptionBool* alh_opt = this->option<ConfigOptionBool>("adaptive_layer_height");
        ConfigOptionEnum<PrintSequence>* ps_opt = this->option<ConfigOptionEnum<PrintSequence>>("print_sequence");

        ConfigOptionEnum<TimelapseType>* timelapse_opt = this->option<ConfigOptionEnum<TimelapseType>>("timelapse_type");
        bool is_smooth_timelapse = timelapse_opt != nullptr && timelapse_opt->value == TimelapseType::tlSmooth;
        if (!is_smooth_timelapse && (used_filaments == 1 || (ps_opt->value == PrintSequence::ByObject && num_objects > 1))) {
            if (ept_opt->value) {
                ept_opt->value = false;
                changed_keys.push_back("enable_prime_tower");
            }
            //ept_opt->value = false;
        }

        if (ept_opt->value) {
            if (islh_opt) {
                if (islh_opt->value) {
                    islh_opt->value = false;
                    changed_keys.push_back("independent_support_layer_height");
                }
                //islh_opt->value = false;
            }
            //if (alh_opt) {
            //    if (alh_opt->value) {
            //        alh_opt->value = false;
            //        changed_keys.push_back("adaptive_layer_height");
            //    }
            //    //alh_opt->value = false;
            //}
        }
        /* BBS：MusangKing - use "global->support->Independent support layer height" widget to replace previous assignment
        else {
            if (islh_opt) {
                if (!islh_opt->value) {
                    islh_opt->value = true;
                    changed_keys.push_back("independent_support_layer_height");
                }
                //islh_opt->value = true;
            }
        }
        */
    }

    return changed_keys;
}

void  handle_legacy_sla(DynamicPrintConfig &config)
{
    for (std::string corr : {"relative_correction", "material_correction"}) {
        if (config.has(corr)) {
            if (std::string corr_x = corr + "_x"; !config.has(corr_x)) {
                auto* opt = config.opt<ConfigOptionFloat>(corr_x, true);
                opt->value = config.opt<ConfigOptionFloats>(corr)->values[0];
            }

            if (std::string corr_y = corr + "_y"; !config.has(corr_y)) {
                auto* opt = config.opt<ConfigOptionFloat>(corr_y, true);
                opt->value = config.opt<ConfigOptionFloats>(corr)->values[0];
            }

            if (std::string corr_z = corr + "_z"; !config.has(corr_z)) {
                auto* opt = config.opt<ConfigOptionFloat>(corr_z, true);
                opt->value = config.opt<ConfigOptionFloats>(corr)->values[1];
            }
        }
    }
}

void DynamicPrintConfig::set_num_extruders(unsigned int num_extruders)
{
    const auto &defaults = FullPrintConfig::defaults();
    for (const std::string &key : print_config_def.extruder_option_keys()) {
        if (key == "default_filament_profile")
            // Don't resize this field, as it is presented to the user at the "Dependencies" page of the Printer profile and we don't want to present
            // empty fields there, if not defined by the system profile.
            continue;
        auto *opt = this->option(key, false);
        assert(opt != nullptr);
        assert(opt->is_vector());
        if (opt != nullptr && opt->is_vector())
            static_cast<ConfigOptionVectorBase*>(opt)->resize(num_extruders, defaults.option(key));
    }
}

// BBS
void DynamicPrintConfig::set_num_filaments(unsigned int num_filaments)
{
    const auto& defaults = FullPrintConfig::defaults();
    for (const std::string& key : print_config_def.filament_option_keys()) {
        if (key == "default_filament_profile" || key == "filament_flow_support" ||
            key == "filament_flow_step_size" || is_filament_flow_variant_option(key))
            // Flow-variant options use declaration-driven segmented storage and are
            // normalized separately by Preset::normalize().
            continue;
        auto* opt = this->option(key, false);
        assert(opt != nullptr);
        assert(opt->is_vector());
        if (opt != nullptr && opt->is_vector())
            static_cast<ConfigOptionVectorBase*>(opt)->resize(num_filaments, defaults.option(key));
    }
}

//BBS: pass map to recording all invalid valies
std::map<std::string, std::string> DynamicPrintConfig::validate(bool under_cli)
{
    // Full print config is initialized from the defaults.
    const ConfigOption *opt = this->option("printer_technology", false);
    auto printer_technology = (opt == nullptr) ? ptFFF : static_cast<PrinterTechnology>(dynamic_cast<const ConfigOptionEnumGeneric*>(opt)->value);
    switch (printer_technology) {
    case ptFFF:
    {
        FullPrintConfig fpc;
        fpc.apply(*this, true);
        // Verify this print options through the FullPrintConfig.
        return Slic3r::validate(fpc, under_cli);
    }
    default:
        //FIXME no validation on SLA data?
        return std::map<std::string, std::string>();
    }
}

std::string DynamicPrintConfig::get_filament_type(std::string &displayed_filament_type, int id)
{
    auto* filament_id = dynamic_cast<const ConfigOptionStrings*>(this->option("filament_ids"));
    auto* filament_type = dynamic_cast<const ConfigOptionStrings*>(this->option("filament_type"));
    auto* filament_is_support = dynamic_cast<const ConfigOptionBools*>(this->option("filament_is_support"));

    if (!filament_type)
        return "";

    if (!filament_is_support) {
        if (filament_type) {
            displayed_filament_type = filament_type->get_at(id);
            return filament_type->get_at(id);
        }
        else {
            displayed_filament_type = "";
            return "";
        }
    }
    else {
        bool is_support = filament_is_support ? filament_is_support->get_at(id) : false;
        if (is_support) {
            if (filament_id) {
                if (filament_id->get_at(id) == "GFS00") {
                    displayed_filament_type = "Sup.PLA";
                    return "PLA-S";
                }
                else if (filament_id->get_at(id) == "GFS01") {
                    displayed_filament_type = "Sup.PA";
                    return "PA-S";
                }
                else {
                    if (filament_type->get_at(id) == "PLA") {
                        displayed_filament_type = "Sup.PLA";
                        return "PLA-S";
                    }
                    else if (filament_type->get_at(id) == "PA") {
                        displayed_filament_type = "Sup.PA";
                        return "PA-S";
                    }
                    else {
                        displayed_filament_type = filament_type->get_at(id);
                        return filament_type->get_at(id);
                    }
                }
            }
            else {
                if (filament_type->get_at(id) == "PLA") {
                    displayed_filament_type = "Sup.PLA";
                    return "PLA-S";
                } else if (filament_type->get_at(id) == "PA") {
                    displayed_filament_type = "Sup.PA";
                    return "PA-S";
                } else {
                    displayed_filament_type = filament_type->get_at(id);
                    return filament_type->get_at(id);
                }
            }
        }
        else {
            displayed_filament_type = filament_type->get_at(id);
            return filament_type->get_at(id);
        }
    }
    return "PLA";
}

bool DynamicPrintConfig::is_custom_defined()
{
    auto* is_custom_defined = dynamic_cast<const ConfigOptionStrings*>(this->option("is_custom_defined"));
    if (!is_custom_defined || is_custom_defined->empty())
        return false;
    if (is_custom_defined->get_at(0) == "1")
        return true;
    return false;
}

//BBS: pass map to recording all invalid valies
//FIXME localize this function.
std::map<std::string, std::string> validate(const FullPrintConfig &cfg, bool under_cli)
{
    std::map<std::string, std::string> error_message;
    // --layer-height
    if (cfg.get_abs_value("layer_height") <= 0) {
        error_message.emplace("layer_height", L("invalid value ") + std::to_string(cfg.get_abs_value("layer_height")));
    }
    else if (fabs(fmod(cfg.get_abs_value("layer_height"), SCALING_FACTOR)) > 1e-4) {
        error_message.emplace("layer_height", L("invalid value ") + std::to_string(cfg.get_abs_value("layer_height")));
    }

    // --first-layer-height
    if (cfg.initial_layer_print_height.value <= 0) {
        error_message.emplace("initial_layer_print_height", L("invalid value ") + std::to_string(cfg.initial_layer_print_height.value));
    }

    // --filament-diameter
    for (double fd : cfg.filament_diameter.values)
        if (fd < 1) {
            error_message.emplace("filament_diameter", L("invalid value ") + cfg.filament_diameter.serialize());
            break;
        }

    // --nozzle-diameter
    for (double nd : cfg.nozzle_diameter.values)
        if (nd < 0.005) {
            error_message.emplace("nozzle_diameter", L("invalid value ") + cfg.nozzle_diameter.serialize());
            break;
        }

    // --perimeters
    if (cfg.wall_loops.value < 0) {
        error_message.emplace("wall_loops", L("invalid value ") + std::to_string(cfg.wall_loops.value));
    }

    // --solid-layers
    if (cfg.top_shell_layers < 0) {
        error_message.emplace("top_shell_layers", L("invalid value ") + std::to_string(cfg.top_shell_layers));
    }
    if (cfg.bottom_shell_layers < 0) {
        error_message.emplace("bottom_shell_layers", L("invalid value ") + std::to_string(cfg.bottom_shell_layers));
    }

    if (cfg.use_firmware_retraction.value &&
        cfg.gcode_flavor.value != gcfKlipper &&
        cfg.gcode_flavor.value != gcfSmoothie &&
        cfg.gcode_flavor.value != gcfRepRapSprinter &&
        cfg.gcode_flavor.value != gcfRepRapFirmware &&
        cfg.gcode_flavor.value != gcfMarlinLegacy &&
        cfg.gcode_flavor.value != gcfMarlinFirmware &&
        cfg.gcode_flavor.value != gcfMachinekit &&
        cfg.gcode_flavor.value != gcfRepetier)
        error_message.emplace("use_firmware_retraction","--use-firmware-retraction is only supported by Klipper, Marlin, Smoothie, RepRapFirmware, Repetier and Machinekit firmware");

    if (cfg.use_firmware_retraction.value)
        for (unsigned char wipe : cfg.wipe.values)
             if (wipe)
                error_message.emplace("use_firmware_retraction", "--use-firmware-retraction is not compatible with --wipe");
                
    // --gcode-flavor
    if (! print_config_def.get("gcode_flavor")->has_enum_value(cfg.gcode_flavor.serialize())) {
        error_message.emplace("gcode_flavor", L("invalid value ") + cfg.gcode_flavor.serialize());
    }

    // --fill-pattern
    if (! print_config_def.get("sparse_infill_pattern")->has_enum_value(cfg.sparse_infill_pattern.serialize())) {
        error_message.emplace("sparse_infill_pattern", L("invalid value ") + cfg.sparse_infill_pattern.serialize());
    }

    // --top-fill-pattern
    if (! print_config_def.get("top_surface_pattern")->has_enum_value(cfg.top_surface_pattern.serialize())) {
        error_message.emplace("top_surface_pattern", L("invalid value ") + cfg.top_surface_pattern.serialize());
    }

    // --bottom-fill-pattern
    if (! print_config_def.get("bottom_surface_pattern")->has_enum_value(cfg.bottom_surface_pattern.serialize())) {
        error_message.emplace("bottom_surface_pattern", L("invalid value ") + cfg.bottom_surface_pattern.serialize());
    }

    // --soild-fill-pattern
    if (!print_config_def.get("internal_solid_infill_pattern")->has_enum_value(cfg.internal_solid_infill_pattern.serialize())) {
        error_message.emplace("internal_solid_infill_pattern", L("invalid value ") + cfg.internal_solid_infill_pattern.serialize());
    }

    // --skirt-height
    if (cfg.skirt_height < 0) {
        error_message.emplace("skirt_height", L("invalid value ") + std::to_string(cfg.skirt_height));
    }

    // --bridge-flow-ratio
    if (cfg.bridge_flow <= 0) {
        error_message.emplace("bridge_flow", L("invalid value ") + std::to_string(cfg.bridge_flow));
    }
    
    // --bridge-flow-ratio
    if (cfg.bridge_flow <= 0) {
        error_message.emplace("internal_bridge_flow", L("invalid value ") + std::to_string(cfg.internal_bridge_flow));
    }

    // extruder clearance
    if (cfg.extruder_clearance_radius <= 0) {
        error_message.emplace("extruder_clearance_radius", L("invalid value ") + std::to_string(cfg.extruder_clearance_radius));
    }
    if (cfg.extruder_clearance_height_to_rod <= 0) {
        error_message.emplace("extruder_clearance_height_to_rod", L("invalid value ") + std::to_string(cfg.extruder_clearance_height_to_rod));
    }
    if (cfg.extruder_clearance_height_to_lid <= 0) {
        error_message.emplace("extruder_clearance_height_to_lid", L("invalid value ") + std::to_string(cfg.extruder_clearance_height_to_lid));
    }
    if (cfg.nozzle_height <= 0)
        error_message.emplace("nozzle_height", L("invalid value ") + std::to_string(cfg.nozzle_height));

    // --extrusion-multiplier
    for (double em : cfg.filament_flow_ratio.values)
        if (em <= 0) {
            error_message.emplace("filament_flow_ratio", L("invalid value ") + cfg.filament_flow_ratio.serialize());
            break;
        }

    // --spiral-vase
    //for non-cli case, we will popup dialog for spiral mode correction
    if (cfg.spiral_mode && under_cli) {
        // Note that we might want to have more than one perimeter on the bottom
        // solid layers.
        if (cfg.wall_loops != 1) {
            error_message.emplace("wall_loops", L("Invalid value when spiral vase mode is enabled: ") + std::to_string(cfg.wall_loops));
            //return "Can't make more than one perimeter when spiral vase mode is enabled";
            //return "Can't make less than one perimeter when spiral vase mode is enabled";
        }

        if (cfg.sparse_infill_density > 0) {
            error_message.emplace("sparse_infill_density", L("Invalid value when spiral vase mode is enabled: ") + std::to_string(cfg.sparse_infill_density));
            //return "Spiral vase mode can only print hollow objects, so you need to set Fill density to 0";
        }

        if (cfg.top_shell_layers > 0) {
            error_message.emplace("top_shell_layers", L("Invalid value when spiral vase mode is enabled: ") + std::to_string(cfg.top_shell_layers));
            //return "Spiral vase mode is not compatible with top solid layers";
        }

        if (cfg.enable_support ) {
            error_message.emplace("enable_support", L("Invalid value when spiral vase mode is enabled: ") + std::to_string(cfg.enable_support));
            //return "Spiral vase mode is not compatible with support";
        }
        if (cfg.enforce_support_layers > 0) {
            error_message.emplace("enforce_support_layers", L("Invalid value when spiral vase mode is enabled: ") + std::to_string(cfg.enforce_support_layers));
            //return "Spiral vase mode is not compatible with support";
        }
    }

    // extrusion widths
    {
        double max_nozzle_diameter = 0.;
        for (double dmr : cfg.nozzle_diameter.values)
            max_nozzle_diameter = std::max(max_nozzle_diameter, dmr);
        const char *widths[] = {
            "outer_wall_line_width",
            "inner_wall_line_width",
            "sparse_infill_line_width",
            "internal_solid_infill_line_width",
            "top_surface_line_width",
            "support_line_width",
            "initial_layer_line_width",
            "skin_infill_line_width",
            "skeleton_infill_line_width"};
        for (size_t i = 0; i < sizeof(widths) / sizeof(widths[i]); ++ i) {
            std::string key(widths[i]);
            if (cfg.get_abs_value(key, max_nozzle_diameter) > MAX_LINE_WIDTH_MULTIPLIER * max_nozzle_diameter) {
                error_message.emplace(key, L("too large line width ") + std::to_string(cfg.get_abs_value(key)));
                //return std::string("Too Large line width: ") + key;
            }
        }
    }

    // Out of range validation of numeric values.
    for (const std::string &opt_key : cfg.keys()) {
        const ConfigOption      *opt    = cfg.optptr(opt_key);
        assert(opt != nullptr);
        const ConfigOptionDef   *optdef = print_config_def.get(opt_key);
        assert(optdef != nullptr);
        bool out_of_range = false;
        switch (opt->type()) {
        case coFloat:
        case coPercent:
        case coFloatOrPercent:
        {
            auto *fopt = static_cast<const ConfigOptionFloat*>(opt);
            out_of_range = fopt->value < optdef->min || fopt->value > optdef->max;
            break;
        }
        case coFloats:
        case coPercents:
            for (double v : static_cast<const ConfigOptionVector<double>*>(opt)->values)
                if (v < optdef->min || v > optdef->max) {
                    out_of_range = true;
                    break;
                }
            break;
        case coInt:
        {
            auto *iopt = static_cast<const ConfigOptionInt*>(opt);
            out_of_range = iopt->value < optdef->min || iopt->value > optdef->max;
            break;
        }
        case coInts:
            for (int v : static_cast<const ConfigOptionVector<int>*>(opt)->values)
                if (v < optdef->min || v > optdef->max) {
                    out_of_range = true;
                    break;
                }
            break;
        default:;
        }
        if (out_of_range) {
            if (error_message.find(opt_key) == error_message.end())
                error_message.emplace(opt_key, opt->serialize() + L(" not in range ") +"[" + std::to_string(optdef->min) + "," + std::to_string(optdef->max) + "]");
            //return std::string("Value out of range: " + opt_key);
        }
    }

    // The configuration is valid.
    return error_message;
}

// Declare and initialize static caches of StaticPrintConfig derived classes.
#define PRINT_CONFIG_CACHE_ELEMENT_DEFINITION(r, data, CLASS_NAME) StaticPrintConfig::StaticCache<class Slic3r::CLASS_NAME> BOOST_PP_CAT(CLASS_NAME::s_cache_, CLASS_NAME);
#define PRINT_CONFIG_CACHE_ELEMENT_INITIALIZATION(r, data, CLASS_NAME) Slic3r::CLASS_NAME::initialize_cache();
#define PRINT_CONFIG_CACHE_INITIALIZE(CLASSES_SEQ) \
    BOOST_PP_SEQ_FOR_EACH(PRINT_CONFIG_CACHE_ELEMENT_DEFINITION, _, BOOST_PP_TUPLE_TO_SEQ(CLASSES_SEQ)) \
    int print_config_static_initializer() { \
        /* Putting a trace here to avoid the compiler to optimize out this function. */ \
        BOOST_LOG_TRIVIAL(trace) << "Initializing StaticPrintConfigs"; \
        BOOST_PP_SEQ_FOR_EACH(PRINT_CONFIG_CACHE_ELEMENT_INITIALIZATION, _, BOOST_PP_TUPLE_TO_SEQ(CLASSES_SEQ)) \
        return 1; \
    }
// NEOTKO_NEOARACHNE_TAG Inc1 (port s134) — PrintRegionConfigBase must be listed here so its
// static cache (s_cache_PrintRegionConfigBase) is DEFINED and initialized. After the Base/Derived
// split it is its own StaticPrintConfig class; without this entry the linker reports an undefined
// symbol for the base cache. Base must come before the derived PrintRegionConfig.
PRINT_CONFIG_CACHE_INITIALIZE((
    PrintObjectConfig, PrintRegionConfigBase, PrintRegionConfig, MachineEnvelopeConfig, GCodeConfig, PrintConfig, FullPrintConfig,
    SLAMaterialConfig, SLAPrintConfig, SLAPrintObjectConfig, SLAPrinterConfig, SLAFullPrintConfig))
static int print_config_static_initialized = print_config_static_initializer();

//BBS: remove unused command currently
CLIActionsConfigDef::CLIActionsConfigDef()
{
    ConfigOptionDef* def;

    // Actions:
    /*def = this->add("export_obj", coBool);
    def->label = L("Export OBJ");
    def->tooltip = L("Export the model(s) as OBJ.");
    def->set_default_value(new ConfigOptionBool(false));*/

/*
    def = this->add("export_svg", coBool);
    def->label = L("Export SVG");
    def->tooltip = L("Slice the model and export solid slices as SVG.");
    def->set_default_value(new ConfigOptionBool(false));
*/

    /*def = this->add("export_sla", coBool);
    def->label = L("Export SLA");
    def->tooltip = L("Slice the model and export SLA printing layers as PNG.");
    def->cli = "export-sla|sla";
    def->set_default_value(new ConfigOptionBool(false));*/

    def = this->add("export_3mf", coString);
    def->label = L("Export 3MF");
    def->tooltip = L("Export project as 3MF.");
    def->cli_params = "filename.3mf";
    def->set_default_value(new ConfigOptionString("output.3mf"));

    def = this->add("export_slicedata", coString);
    def->label = L("Export slicing data");
    def->tooltip = L("Export slicing data to a folder.");
    def->cli_params = "slicing_data_directory";
    def->set_default_value(new ConfigOptionString("cached_data"));

    def = this->add("load_slicedata", coStrings);
    def->label = L("Load slicing data");
    def->tooltip = L("Load cached slicing data from directory.");
    def->cli_params = "slicing_data_directory";
    def->set_default_value(new ConfigOptionString("cached_data"));

    /*def = this->add("export_amf", coBool);
    def->label = L("Export AMF");
    def->tooltip = L("Export the model(s) as AMF.");
    def->set_default_value(new ConfigOptionBool(false));*/

    def = this->add("export_stl", coBool);
    def->label = L("Export STL");
    def->tooltip = L("Export the objects as single STL.");
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("export_stls", coString);
    def->label = L("Export multiple STLs");
    def->tooltip = L("Export the objects as multiple STLs to directory.");
    def->set_default_value(new ConfigOptionString("stl_path"));

    /*def = this->add("export_gcode", coBool);
    def->label = L("Export G-code");
    def->tooltip = L("Slice the model and export toolpaths as G-code.");
    def->cli = "export-gcode|gcode|g";
    def->set_default_value(new ConfigOptionBool(false));*/

    /*def = this->add("gcodeviewer", coBool);
    // BBS: remove _L()
    def->label = L("G-code viewer");
    def->tooltip = L("Visualize an already sliced and saved G-code.");
    def->cli = "gcodeviewer";
    def->set_default_value(new ConfigOptionBool(false));*/

    def = this->add("slice", coInt);
    def->label = L("Slice");
    def->tooltip = L("Slice the plates: 0-all plates, i-plate i, others-invalid");
    def->cli = "slice";
    def->cli_params = "option";
    def->set_default_value(new ConfigOptionInt(0));

    def = this->add("help", coBool);
    def->label = L("Help");
    def->tooltip = L("Show command help.");
    def->cli = "help|h";
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("uptodate", coBool);
    def->label = L("UpToDate");
    def->tooltip = L("Update the configs values of 3mf to latest.");
    def->cli = "uptodate";
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("downward_check", coStrings);
    def->label = L("downward machines check");
    def->tooltip = L("check whether current machine downward compatible with the machines in the list.");
    def->cli_params = "\"machine1.json;machine2.json;...\"";
    def->set_default_value(new ConfigOptionStrings());

    def = this->add("load_defaultfila", coBool);
    def->label = L("Load default filaments");
    def->tooltip = L("Load first filament as default for those not loaded.");
    def->cli_params = "option";
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("min_save", coBool);
    def->label = L("Minimum save");
    def->tooltip = L("export 3mf with minimum size.");
    def->cli_params = "option";
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("mtcpp", coInt);
    def->label = L("mtcpp");
    def->tooltip = L("max triangle count per plate for slicing.");
    def->cli = "mtcpp";
    def->cli_params = "count";
    def->set_default_value(new ConfigOptionInt(1000000));

    def = this->add("mstpp", coInt);
    def->label = L("mstpp");
    def->tooltip = L("max slicing time per plate in seconds.");
    def->cli = "mstpp";
    def->cli_params = "time";
    def->set_default_value(new ConfigOptionInt(300));

    // must define new params here, otherwise comamnd param check will fail
    def = this->add("no_check", coBool);
    def->label = L("No check");
    def->tooltip = L("Do not run any validity checks, such as G-code path conflicts check.");
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("normative_check", coBool);
    def->label = L("Normative check");
    def->tooltip = L("Check the normative items.");
    def->cli_params = "option";
    def->set_default_value(new ConfigOptionBool(true));

    /*def = this->add("help_fff", coBool);
    def->label = L("Help (FFF options)");
    def->tooltip = L("Show the full list of print/G-code configuration options.");
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("help_sla", coBool);
    def->label = L("Help (SLA options)");
    def->tooltip = L("Show the full list of SLA print configuration options.");
    def->set_default_value(new ConfigOptionBool(false));*/

    def = this->add("info", coBool);
    def->label = L("Output Model Info");
    def->tooltip = L("Output the model's information.");
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("export_settings", coString);
    def->label = L("Export Settings");
    def->tooltip = L("Export settings to a file.");
    def->cli_params = "settings.json";
    def->set_default_value(new ConfigOptionString("output.json"));

    def = this->add("pipe", coString);
    def->label = L("Send progress to pipe");
    def->tooltip = L("Send progress to pipe.");
    def->cli_params = "pipename";
    def->set_default_value(new ConfigOptionString());
}

//BBS: remove unused command currently
CLITransformConfigDef::CLITransformConfigDef()
{
    ConfigOptionDef* def;

    // Transform options:
    /*def = this->add("align_xy", coPoint);
    def->label = L("Align XY");
    def->tooltip = L("Align the model to the given point.");
    def->set_default_value(new ConfigOptionPoint(Vec2d(100,100)));

    def = this->add("cut", coFloat);
    def->label = L("Cut");
    def->tooltip = L("Cut model at the given Z.");
    def->set_default_value(new ConfigOptionFloat(0));*/

/*
    def = this->add("cut_grid", coFloat);
    def->label = L("Cut");
    def->tooltip = L("Cut model in the XY plane into tiles of the specified max size.");
    def->set_default_value(new ConfigOptionPoint());

    def = this->add("cut_x", coFloat);
    def->label = L("Cut");
    def->tooltip = L("Cut model at the given X.");
    def->set_default_value(new ConfigOptionFloat(0));

    def = this->add("cut_y", coFloat);
    def->label = L("Cut");
    def->tooltip = L("Cut model at the given Y.");
    def->set_default_value(new ConfigOptionFloat(0));
*/

    /*def = this->add("center", coPoint);
    def->label = L("Center");
    def->tooltip = L("Center the print around the given center.");
    def->set_default_value(new ConfigOptionPoint(Vec2d(100,100)));*/

    def = this->add("arrange", coInt);
    def->label = L("Arrange Options");
    def->tooltip = L("Arrange options: 0-disable, 1-enable, others-auto");
    def->cli_params = "option";
    //def->cli = "arrange|a";
    def->set_default_value(new ConfigOptionInt(0));

    def = this->add("repetitions", coInt);
    def->label = L("Repetition count");
    def->tooltip = L("Repetition count of the whole model.");
    def->cli_params = "count";
    def->set_default_value(new ConfigOptionInt(1));

    def = this->add("ensure_on_bed", coBool);
    def->label = L("Ensure on bed");
    def->tooltip = L("Lift the object above the bed when it is partially below. Disabled by default.");
    def->set_default_value(new ConfigOptionBool(false));

    /*def = this->add("copy", coInt);
    def->label = L("Copy");
    def->tooltip =L("Duplicate copies of model.");
    def->min = 1;
    def->set_default_value(new ConfigOptionInt(1));*/

    /*def = this->add("duplicate_grid", coPoint);
    def->label = L("Duplicate by grid");
    def->tooltip = L("Multiply copies by creating a grid.");*/

    def = this->add("assemble", coBool);
    def->label = L("Assemble");
    def->tooltip = L("Arrange the supplied models in a plate and merge them in a single model in order to perform actions once.");
    //def->cli = "merge|m";
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("convert_unit", coBool);
    def->label = L("Convert Unit");
    def->tooltip = L("Convert the units of model.");
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("orient", coInt);
    def->label = L("Orient Options");
    def->tooltip = L("Orient options: 0-disable, 1-enable, others-auto");
    //def->cli = "orient|o";
    def->set_default_value(new ConfigOptionInt(0));

    /*def = this->add("repair", coBool);
    def->label = L("Repair");
    def->tooltip = L("Repair the model's meshes if it is non-manifold mesh.");
    def->set_default_value(new ConfigOptionBool(false));*/

    def = this->add("rotate", coFloat);
    def->label = L("Rotate");
    def->tooltip = L("Rotation angle around the Z axis in degrees.");
    def->sidetext = "°";	// degrees, don't need translation
    def->set_default_value(new ConfigOptionFloat(0));

    def = this->add("rotate_x", coFloat);
    def->label = L("Rotate around X");
    def->tooltip = L("Rotation angle around the X axis in degrees.");
    def->sidetext = "°";	// degrees, don't need translation
    def->set_default_value(new ConfigOptionFloat(0));

    def = this->add("rotate_y", coFloat);
    def->label = L("Rotate around Y");
    def->tooltip = L("Rotation angle around the Y axis in degrees.");
    def->sidetext = "°";	// degrees, don't need translation
    def->set_default_value(new ConfigOptionFloat(0));

    def = this->add("scale", coFloat);
    def->label = L("Scale");
    def->tooltip = L("Scale the model by a float factor.");
    def->cli_params = "factor";
    def->set_default_value(new ConfigOptionFloat(1.f));

    /*def = this->add("split", coBool);
    def->label = L("Split");
    def->tooltip = L("Detect unconnected parts in the given model(s) and split them into separate objects.");

    def = this->add("scale_to_fit", coPoint3);
    def->label = L("Scale to Fit");
    def->tooltip = L("Scale to fit the given volume.");
    def->set_default_value(new ConfigOptionPoint3(Vec3d(0,0,0)));*/
}

CLIMiscConfigDef::CLIMiscConfigDef()
{
    ConfigOptionDef* def;

    /*def = this->add("ignore_nonexistent_config", coBool);
    def->label = L("Ignore non-existent config files");
    def->tooltip = L("Do not fail if a file supplied to --load does not exist.");

    def = this->add("config_compatibility", coEnum);
    def->label = L("Forward-compatibility rule when loading configurations from config files and project files (3MF, AMF).");
    def->tooltip = L("This version of Snapmaker_Orca may not understand configurations produced by the newest OrcaSlicer versions. "
                     "For example, newer  may extend the list of supported firmware flavors. One may decide to "
                     "bail out or to substitute an unknown value with a default silently or verbosely.");
    def->enum_keys_map = &ConfigOptionEnum<ForwardCompatibilitySubstitutionRule>::get_enum_values();
    def->enum_values.push_back("disable");
    def->enum_values.push_back("enable");
    def->enum_values.push_back("enable_silent");
    def->enum_labels.push_back(L("Bail out on unknown configuration values"));
    def->enum_labels.push_back(L("Enable reading unknown configuration values by verbosely substituting them with defaults."));
    def->enum_labels.push_back(L("Enable reading unknown configuration values by silently substituting them with defaults."));
    def->set_default_value(new ConfigOptionEnum<ForwardCompatibilitySubstitutionRule>(ForwardCompatibilitySubstitutionRule::Enable));*/

    /*def = this->add("load", coStrings);
    def->label = L("Load config file");
    def->tooltip = L("Load configuration from the specified file. It can be used more than once to load options from multiple files.");*/

    def = this->add("load_settings", coStrings);
    def->label = L("Load General Settings");
    def->tooltip = L("Load process/machine settings from the specified file.");
    def->cli_params = "\"setting1.json;setting2.json\"";
    def->set_default_value(new ConfigOptionStrings());

    def = this->add("load_filaments", coStrings);
    def->label = L("Load Filament Settings");
    def->tooltip = L("Load filament settings from the specified file list.");
    def->cli_params = "\"filament1.json;filament2.json;...\"";
    def->set_default_value(new ConfigOptionStrings());

    def = this->add("skip_objects", coInts);
    def->label = L("Skip Objects");
    def->tooltip = L("Skip some objects in this print.");
    def->cli_params = "\"3,5,10,77\"";
    def->set_default_value(new ConfigOptionInts());

    def = this->add("clone_objects", coInts);
    def->label = L("Clone Objects");
    def->tooltip = L("Clone objects in the load list.");
    def->cli_params = "\"1,3,1,10\"";
    def->set_default_value(new ConfigOptionInts());

    def = this->add("uptodate_settings", coStrings);
    def->label = L("Load uptodate process/machine settings when using uptodate");
    def->tooltip = L("Load uptodate process/machine settings from the specified file when using uptodate.");
    def->cli_params = "\"setting1.json;setting2.json\"";
    def->set_default_value(new ConfigOptionStrings());

    def = this->add("uptodate_filaments", coStrings);
    def->label = L("Load uptodate filament settings when using uptodate");
    def->tooltip = L("Load uptodate filament settings from the specified file when using uptodate.");
    def->cli_params = "\"filament1.json;filament2.json;...\"";
    def->set_default_value(new ConfigOptionStrings());

    def = this->add("downward_check", coBool);
    def->label = L("Downward machines check");
    def->tooltip = L("If enabled, check whether current machine downward compatible with the machines in the list.");
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("downward_settings", coStrings);
    def->label = L("downward machines settings");
    def->tooltip = L("The machine settings list needs to do downward checking.");
    def->cli_params = "\"machine1.json;machine2.json;...\"";
    def->set_default_value(new ConfigOptionStrings());

    def = this->add("load_assemble_list", coString);
    def->label = L("Load assemble list");
    def->tooltip = L("Load assemble object list from config file.");
    def->cli_params = "assemble_list.json";
    def->set_default_value(new ConfigOptionString());

    /*def = this->add("output", coString);
    def->label = L("Output File");
    def->tooltip = L("The file where the output will be written (if not specified, it will be based on the input file).");
    def->cli = "output|o";

    def = this->add("single_instance", coBool);
    def->label = L("Single instance mode");
    def->tooltip = L("If enabled, the command line arguments are sent to an existing instance of GUI OrcaSlicer, "
                     "or an existing Snapmaker_Orca window is activated. "
                     "Overrides the \"single_instance\" configuration value from application preferences.");*/

/*
    def = this->add("autosave", coString);
    def->label = L("Autosave");
    def->tooltip = L("Automatically export current configuration to the specified file.");
*/

    def = this->add("datadir", coString);
    def->label = L("Data directory");
    def->tooltip = L("Load and store settings at the given directory. This is useful for maintaining different profiles or including configurations from a network storage.");


    def = this->add("outputdir", coString);
    def->label = L("Output directory");
    def->tooltip = L("Output directory for the exported files.");
    def->cli_params = "dir";
    def->set_default_value(new ConfigOptionString());

    def = this->add("debug", coInt);
    def->label = L("Debug level");
    def->tooltip = L("Sets debug logging level. 0:fatal, 1:error, 2:warning, 3:info, 4:debug, 5:trace\n");
    def->min = 0;
    def->cli_params = "level";
    def->set_default_value(new ConfigOptionInt(1));

    def = this->add("enable_timelapse", coBool);
    def->label = L("Enable timelapse for print");
    def->tooltip = L("If enabled, this slicing will be considered using timelapse.");
    def->set_default_value(new ConfigOptionBool(false));

#if (defined(_MSC_VER) || defined(__MINGW32__)) && defined(SLIC3R_GUI)
    /*def = this->add("sw_renderer", coBool);
    def->label = L("Render with a software renderer");
    def->tooltip = L("Render with a software renderer. The bundled MESA software renderer is loaded instead of the default OpenGL driver.");
    def->min = 0;*/
#endif /* _MSC_VER */

    def = this->add("load_custom_gcodes", coString);
    def->label = L("Load custom G-code");
    def->tooltip = L("Load custom G-code from json.");
    def->cli_params = "custom_gcode_toolchange.json";
    def->set_default_value(new ConfigOptionString());

    def = this->add("load_filament_ids", coInts);
    def->label = L("Load filament IDs");
    def->tooltip = L("Load filament IDs for each object.");
    def->cli_params = "\"1,2,3,1\"";
    def->set_default_value(new ConfigOptionInts());

    def = this->add("allow_multicolor_oneplate", coBool);
    def->label = L("Allow multiple colors on one plate");
    def->tooltip = L("If enabled, Arrange will allow multiple colors on one plate.");
    def->set_default_value(new ConfigOptionBool(true));

    def = this->add("allow_rotations", coBool);
    def->label = L("Allow rotation when arranging");
    def->tooltip = L("If enabled, Arrange will allow rotation when placing objects.");
    def->set_default_value(new ConfigOptionBool(true));

    def = this->add("avoid_extrusion_cali_region", coBool);
    def->label = L("Avoid extrusion calibrate region when arranging");
    def->tooltip = L("If enabled, Arrange will avoid extrusion calibrate region when placing objects.");
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("skip_modified_gcodes", coBool);
    def->label = L("Skip modified G-code in 3mf");
    def->tooltip = L("Skip the modified G-code in 3mf from Printer or filament Presets.");
    def->cli_params = "option";
    def->set_default_value(new ConfigOptionBool(false));

    def = this->add("makerlab_name", coString);
    def->label = L("MakerLab name");
    def->tooltip = L("MakerLab name to generate this 3mf.");
    def->cli_params = "name";
    def->set_default_value(new ConfigOptionString());

    def = this->add("makerlab_version", coString);
    def->label = L("MakerLab version");
    def->tooltip = L("MakerLab version to generate this 3mf.");
    def->cli_params = "version";
    def->set_default_value(new ConfigOptionString());

    def = this->add("metadata_name", coStrings);
    def->label = L("metadata name list");
    def->tooltip = L("metadata name list added into 3mf.");
    def->cli_params = "\"name1;name2;...\"";
    def->set_default_value(new ConfigOptionStrings());

    def = this->add("metadata_value", coStrings);
    def->label = L("metadata value list");
    def->tooltip = L("metadata value list added into 3mf.");
    def->cli_params = "\"value1;value2;...\"";
    def->set_default_value(new ConfigOptionStrings());

    def = this->add("allow_newer_file", coBool);
    def->label = L("Allow 3mf with newer version to be sliced");
    def->tooltip = L("Allow 3mf with newer version to be sliced.");
    def->cli_params = "option";
    def->set_default_value(new  ConfigOptionBool(false));
}

const CLIActionsConfigDef    cli_actions_config_def;
const CLITransformConfigDef  cli_transform_config_def;
const CLIMiscConfigDef       cli_misc_config_def;

DynamicPrintAndCLIConfig::PrintAndCLIConfigDef DynamicPrintAndCLIConfig::s_def;

void DynamicPrintAndCLIConfig::handle_legacy(t_config_option_key &opt_key, std::string &value) const
{
    if (cli_actions_config_def  .options.find(opt_key) == cli_actions_config_def  .options.end() &&
        cli_transform_config_def.options.find(opt_key) == cli_transform_config_def.options.end() &&
        cli_misc_config_def     .options.find(opt_key) == cli_misc_config_def     .options.end()) {
        PrintConfigDef::handle_legacy(opt_key, value);
    }
}

// SlicingStatesConfigDefs

// Create a new config definition with a label and tooltip
// Note: the L() macro is already used for LABEL and TOOLTIP
#define new_def(OPT_KEY, TYPE, LABEL, TOOLTIP) \
        def = this->add(OPT_KEY, TYPE); \
        def->label = L(LABEL); \
        def->tooltip = L(TOOLTIP);

ReadOnlySlicingStatesConfigDef::ReadOnlySlicingStatesConfigDef()
{
    ConfigOptionDef* def;

    def = this->add("zhop", coFloat);
    def->label = L("Current Z-hop");
    def->tooltip = L("Contains Z-hop present at the beginning of the custom G-code block.");
}

ReadWriteSlicingStatesConfigDef::ReadWriteSlicingStatesConfigDef()
{
    ConfigOptionDef* def;

    def = this->add("position", coFloats);
    def->label = L("Position");
    def->tooltip = L("Position of the extruder at the beginning of the custom G-code block. If the custom G-code travels somewhere else, "
                     "it should write to this variable so Snapmaker Orca knows where it travels from when it gets control back.");

    def = this->add("e_retracted", coFloats);
    def->label = L("Retraction");
    def->tooltip = L("Retraction state at the beginning of the custom G-code block. If the custom G-code moves the extruder axis, "
                     "it should write to this variable so Snapmaker Orca de-retracts correctly when it gets control back.");

    def = this->add("e_restart_extra", coFloats);
    def->label = L("Extra de-retraction");
    def->tooltip = L("Currently planned extra extruder priming after de-retraction.");

   def = this->add("e_position", coFloats);
   def->label = L("Absolute E position");
   def->tooltip = L("Current position of the extruder axis. Only used with absolute extruder addressing.");
}

OtherSlicingStatesConfigDef::OtherSlicingStatesConfigDef()
{
    ConfigOptionDef* def;

    def = this->add("current_extruder", coInt);
    def->label = L("Current extruder");
    def->tooltip = L("Zero-based index of currently used extruder.");

    def = this->add("current_object_idx", coInt);
    def->label = L("Current object index");
    def->tooltip = L("Specific for sequential printing. Zero-based index of currently printed object.");

    def = this->add("has_wipe_tower", coBool);
    def->label = L("Has wipe tower");
    def->tooltip = L("Whether or not wipe tower is being generated in the print.");

    def = this->add("initial_extruder", coInt);
    def->label = L("Initial extruder");
    def->tooltip = L("Zero-based index of the first extruder used in the print. Same as initial_tool.");

    def = this->add("initial_tool", coInt);
    def->label = L("Initial tool");
    def->tooltip = L("Zero-based index of the first extruder used in the print. Same as initial_extruder.");

    def = this->add("is_extruder_used", coBools);
    def->label = L("Is extruder used?");
    def->tooltip = L("Vector of booleans stating whether a given extruder is used in the print.");

    // Options from PS not used in Orca
    //    def = this->add("initial_filament_type", coString);
    //    def->label = L("Initial filament type");
    //    def->tooltip = L("String containing filament type of the first used extruder.");

    def          = this->add("has_single_extruder_multi_material_priming", coBool);
    def->label   = L("Has single extruder MM priming");
    def->tooltip = L("Are the extra multi-material priming regions used in this print?");

    new_def("initial_no_support_extruder", coInt, "Initial no support extruder", "Zero-based index of the first extruder used for printing without support. Same as initial_no_support_tool.");
    new_def("in_head_wrap_detect_zone", coBool, "In head wrap detect zone", "Indicates if the first layer overlaps with the head wrap zone.");
}

PrintStatisticsConfigDef::PrintStatisticsConfigDef()
{
    ConfigOptionDef* def;

    def = this->add("extruded_volume", coFloats);
    def->label = L("Volume per extruder");
    def->tooltip = L("Total filament volume extruded per extruder during the entire print.");

    def = this->add("total_toolchanges", coInt);
    def->label = L("Total tool changes");
    def->tooltip = L("Number of tool changes during the print.");

    def = this->add("extruded_volume_total", coFloat);
    def->label = L("Total volume");
    def->tooltip = L("Total volume of filament used during the entire print.");

    def = this->add("extruded_weight", coFloats);
    def->label = L("Weight per extruder");
    def->tooltip = L("Weight per extruder extruded during the entire print. Calculated from filament_density value in Filament Settings.");

    def = this->add("extruded_weight_total", coFloat);
    def->label = L("Total weight");
    def->tooltip = L("Total weight of the print. Calculated from filament_density value in Filament Settings.");

    def = this->add("total_layer_count", coInt);
    def->label = L("Total layer count");
    def->tooltip = L("Number of layers in the entire print.");

    // Options from PS not used in Orca
    /*    def = this->add("normal_print_time", coString);
    def->label = L("Print time (normal mode)");
    def->tooltip = L("Estimated print time when printed in normal mode (i.e. not in silent mode). Same as print_time.");

    def = this->add("num_printing_extruders", coInt);
    def->label = L("Number of printing extruders");
    def->tooltip = L("Number of extruders used during the print.");

    def = this->add("print_time", coString);
    def->label = L("Print time (normal mode)");
    def->tooltip = L("Estimated print time when printed in normal mode (i.e. not in silent mode). Same as normal_print_time.");

    def = this->add("printing_filament_types", coString);
    def->label = L("Used filament types");
    def->tooltip = L("Comma-separated list of all filament types used during the print.");

    def = this->add("silent_print_time", coString);
    def->label = L("Print time (silent mode)");
    def->tooltip = L("Estimated print time when printed in silent mode.");

    def = this->add("total_cost", coFloat);
    def->label = L("Total cost");
    def->tooltip = L("Total cost of all material used in the print. Calculated from filament_cost value in Filament Settings.");

    def = this->add("total_weight", coFloat);
    def->label = L("Total weight");
    def->tooltip = L("Total weight of the print. Calculated from filament_density value in Filament Settings.");

    def = this->add("total_wipe_tower_cost", coFloat);
    def->label = L("Total wipe tower cost");
    def->tooltip = L("Total cost of the material wasted on the wipe tower. Calculated from filament_cost value in Filament Settings.");

    def = this->add("total_wipe_tower_filament", coFloat);
    def->label = L("Wipe tower volume");
    def->tooltip = L("Total filament volume extruded on the wipe tower.");

    def = this->add("used_filament", coFloat);
    def->label = L("Used filament");
    def->tooltip = L("Total length of filament used in the print.");*/
}

ObjectsInfoConfigDef::ObjectsInfoConfigDef()
{
    ConfigOptionDef* def;

    def = this->add("num_objects", coInt);
    def->label = L("Number of objects");
    def->tooltip = L("Total number of objects in the print.");

    def = this->add("num_instances", coInt);
    def->label = L("Number of instances");
    def->tooltip = L("Total number of object instances in the print, summed over all objects.");

    def = this->add("scale", coStrings);
    def->label = L("Scale per object");
    def->tooltip = L("Contains a string with the information about what scaling was applied to the individual objects. "
                     "Indexing of the objects is zero-based (first object has index 0).\n"
                     "Example: 'x:100% y:50% z:100'.");

    def = this->add("input_filename_base", coString);
    def->label = L("Input filename without extension");
    def->tooltip = L("Source filename of the first object, without extension.");

    new_def("input_filename", coString, "Full input filename", "Source filename of the first object.");
    new_def("plate_name", coString, "Plate name", "Name of the plate sliced.");
}

DimensionsConfigDef::DimensionsConfigDef()
{
    ConfigOptionDef* def;

    const std::string point_tooltip   = L("The vector has two elements: x and y coordinate of the point. Values in mm.");
    const std::string bb_size_tooltip = L("The vector has two elements: x and y dimension of the bounding box. Values in mm.");

    def = this->add("first_layer_print_convex_hull", coPoints);
    def->label = L("First layer convex hull");
    def->tooltip = L("Vector of points of the first layer convex hull. Each element has the following format:"
                     "'[x, y]' (x and y are floating-point numbers in mm).");

    def = this->add("first_layer_print_min", coFloats);
    def->label = L("Bottom-left corner of first layer bounding box");
    def->tooltip = point_tooltip;

    def = this->add("first_layer_print_max", coFloats);
    def->label = L("Top-right corner of first layer bounding box");
    def->tooltip = point_tooltip;

    def = this->add("first_layer_print_size", coFloats);
    def->label = L("Size of the first layer bounding box");
    def->tooltip = bb_size_tooltip;

    def = this->add("print_bed_min", coFloats);
    def->label = L("Bottom-left corner of print bed bounding box");
    def->tooltip = point_tooltip;

    def = this->add("print_bed_max", coFloats);
    def->label = L("Top-right corner of print bed bounding box");
    def->tooltip = point_tooltip;

    def = this->add("print_bed_size", coFloats);
    def->label = L("Size of the print bed bounding box");
    def->tooltip = bb_size_tooltip;

    new_def("first_layer_center_no_wipe_tower", coFloats, "First layer center without wipe tower", point_tooltip);
    new_def("first_layer_height", coFloat, "First layer height", "Height of the first layer.");
}

TemperaturesConfigDef::TemperaturesConfigDef()
{
    ConfigOptionDef* def;

    new_def("bed_temperature", coInts, "Bed temperature", "Vector of bed temperatures for each extruder/filament.")
    new_def("bed_temperature_initial_layer", coInts, "Initial layer bed temperature", "Vector of initial layer bed temperatures for each extruder/filament. Provides the same value as first_layer_bed_temperature.")
    new_def("bed_temperature_initial_layer_single", coInt, "Initial layer bed temperature (max of used filaments)", "Initial layer bed temperature for a mixed print. This value is the maximum initial layer bed temperature over all used extruders/filaments.")
    new_def("chamber_temperature", coInts, "Chamber temperature", "Vector of chamber temperatures for each extruder/filament.")
    new_def("overall_chamber_temperature", coInt, "Overall chamber temperature", "Overall chamber temperature. This value is the maximum chamber temperature of any extruder/filament used.")
    new_def("first_layer_bed_temperature", coInts, "First layer bed temperature", "Vector of first layer bed temperatures for each extruder/filament. Provides the same value as bed_temperature_initial_layer.")
    new_def("first_layer_temperature", coInts, "First layer temperature", "Vector of first layer temperatures for each extruder/filament.")
}


TimestampsConfigDef::TimestampsConfigDef()
{
    ConfigOptionDef* def;

    def = this->add("timestamp", coString);
    def->label = L("Timestamp");
    def->tooltip = L("String containing current time in yyyyMMdd-hhmmss format.");

    def = this->add("year", coInt);
    def->label = L("Year");

    def = this->add("month", coInt);
    def->label = L("Month");

    def = this->add("day", coInt);
    def->label = L("Day");

    def = this->add("hour", coInt);
    def->label = L("Hour");

    def = this->add("minute", coInt);
    def->label = L("Minute");

    def = this->add("second", coInt);
    def->label = L("Second");
}

OtherPresetsConfigDef::OtherPresetsConfigDef()
{
    ConfigOptionDef* def;

    def = this->add("print_preset", coString);
    def->label = L("Print preset name");
    def->tooltip = L("Name of the print preset used for slicing.");

    def = this->add("filament_preset", coString);
    def->label = L("Filament preset name");
    def->tooltip = L("Names of the filament presets used for slicing. The variable is a vector "
                     "containing one name for each extruder.");

    def = this->add("printer_preset", coString);
    def->label = L("Printer preset name");
    def->tooltip = L("Name of the printer preset used for slicing.");

    def = this->add("physical_printer_preset", coString);
    def->label = L("Physical printer name");
    def->tooltip = L("Name of the physical printer used for slicing.");

    def          = this->add("num_extruders", coInt);
    def->label   = L("Number of extruders");
    def->tooltip = L("Total number of extruders, regardless of whether they are used in the current print.");
}


static std::map<t_custom_gcode_key, t_config_option_keys> s_CustomGcodeSpecificPlaceholders{
    // Machine G-code
    {"machine_start_gcode",         {}},
    {"machine_end_gcode",           {"layer_num", "layer_z", "max_layer_z", "filament_extruder_id"}},
    {"before_layer_change_gcode",   {"layer_num", "layer_z", "max_layer_z"}},
    {"layer_change_gcode",          {"layer_num", "layer_z", "max_layer_z"}},
    {"timelapse_gcode",             {"layer_num", "layer_z", "max_layer_z"}},
    {"change_filament_gcode",       {"layer_num", "layer_z", "max_layer_z", "next_extruder", "previous_extruder", "fan_speed",
                               "first_flush_volume", "flush_length_1", "flush_length_2", "flush_length_3", "flush_length_4",
                               "new_filament_e_feedrate", "new_filament_temp", "new_retract_length",
                               "new_retract_length_toolchange", "old_filament_e_feedrate", "old_filament_temp", "old_retract_length",
                               "old_retract_length_toolchange", "relative_e_axis", "second_flush_volume", "toolchange_count", "toolchange_z",
                               "travel_point_1_x", "travel_point_1_y", "travel_point_2_x", "travel_point_2_y", "travel_point_3_x",
                               "travel_point_3_y", "x_after_toolchange", "y_after_toolchange", "z_after_toolchange", "next_wipe_x", "next_wipe_y"}},
    {"change_extrusion_role_gcode", {"layer_num", "layer_z", "extrusion_role", "last_extrusion_role"}},
    {"printing_by_object_gcode",    {}},
    {"machine_pause_gcode",         {}},
    {"template_custom_gcode",       {}},
    // Filament G-code
    {"filament_start_gcode",        {"filament_extruder_id"}},
    {"filament_end_gcode",          {"layer_num", "layer_z", "max_layer_z", "filament_extruder_id"}},
};

const std::map<t_custom_gcode_key, t_config_option_keys>& custom_gcode_specific_placeholders()
{
    return s_CustomGcodeSpecificPlaceholders;
}

CustomGcodeSpecificConfigDef::CustomGcodeSpecificConfigDef()
{
    ConfigOptionDef* def;

// Common Defs
    def = this->add("layer_num", coInt);
    def->label = L("Layer number");
    def->tooltip = L("Index of the current layer. One-based (i.e. first layer is number 1).");

    def = this->add("layer_z", coFloat);
    def->label = L("Layer Z");
    def->tooltip = L("Height of the current layer above the print bed, measured to the top of the layer.");

    def = this->add("max_layer_z", coFloat);
    def->label = L("Maximal layer Z");
    def->tooltip = L("Height of the last layer above the print bed.");

    def = this->add("filament_extruder_id", coInt);
    def->label = L("Filament extruder ID");
    def->tooltip = L("The current extruder ID. The same as current_extruder.");

// change_filament_gcode
    new_def("previous_extruder", coInt, "Previous extruder", "Index of the extruder that is being unloaded. The index is zero based (first extruder has index 0).");
    new_def("next_extruder", coInt, "Next extruder", "Index of the extruder that is being loaded. The index is zero based (first extruder has index 0).");
    new_def("relative_e_axis", coBool, "Relative e-axis", "Indicates if relative positioning is being used.");
    new_def("toolchange_count", coInt, "Toolchange count", "The number of toolchanges throught the print.");
    new_def("fan_speed", coNone, "", ""); //Option is no longer used and is zeroed by placeholder parser for compatability
    new_def("old_retract_length", coFloat, "Old retract length", "The retraction length of the previous filament");
    new_def("new_retract_length", coFloat, "New retract length", "The retraction lenght of the new filament");
    new_def("old_retract_length_toolchange", coFloat, "Old retract length toolchange", "The toolchange retraction length of the previous filament");
    new_def("new_retract_length_toolchange", coFloat, "New retract length toolchange", "The toolchange retraction length of the new filament");
    new_def("old_filament_temp", coInt, "Old filament temp", "The old filament temp");
    new_def("new_filament_temp", coInt, "New filament temp", "The new filament temp");
    new_def("x_after_toolchange", coFloat, "X after toolchange", "The x pos after toolchange");
    new_def("y_after_toolchange", coFloat, "Y after toolchange", "The y pos after toolchange");
    new_def("z_after_toolchange", coFloat, "Z after toolchange", "The z pos after toolchange");
    new_def("first_flush_volume", coFloat, "First flush volume", "The first flush volume");
    new_def("second_flush_volume", coFloat, "Second flush volume", "The second flush volume");
    new_def("old_filament_e_feedrate", coInt, "Old filament e feedrate", "The old filament extruder feedrate");
    new_def("new_filament_e_feedrate", coInt, "New filament e feedrate", "The new filament extruder feedrate");
    new_def("travel_point_1_x", coFloat, "Travel point 1 x", "The travel point 1 x");
    new_def("travel_point_1_y", coFloat, "Travel point 1 y", "The travel point 1 y");
    new_def("travel_point_2_x", coFloat, "Travel point 2 x", "The travel point 2 x");
    new_def("travel_point_2_y", coFloat, "Travel point 2 y", "The travel point 2 y");
    new_def("travel_point_3_x", coFloat, "Travel point 3 x", "The travel point 3 x");
    new_def("travel_point_3_y", coFloat, "Travel point 3 y", "The travel point 3 y");
    new_def("flush_length_1", coFloat, "Flush Length 1", "The first flush length");
    new_def("flush_length_2", coFloat, "Flush Length 2", "The second flush length");
    new_def("flush_length_3", coFloat, "Flush Length 3", "The third flush length");
    new_def("flush_length_4", coFloat, "Flush Length 4", "The fourth flush length");
    new_def("next_wipe_x", coFloat, "Next Wipe X", "For Snapmaker Artision, next x after toolchange");
    new_def("next_wipe_y", coFloat, "Next Wipe Y", "For Snapmaker Artision, next y after toolchange");

// change_extrusion_role_gcode
    std::string extrusion_role_types = "Possible Values:\n[\"Perimeter\", \"ExternalPerimeter\", "
                                                     "\"OverhangPerimeter\", \"InternalInfill\", \"SolidInfill\", \"TopSolidInfill\", \"BottomSurface\", \"BridgeInfill\", \"GapFill\", \"Ironing\", "
                                                     "\"Skirt\", \"Brim\", \"SupportMaterial\", \"SupportMaterialInterface\", \"SupportTransition\", \"WipeTower\", \"Mixed\"]";

    new_def("extrusion_role", coString, "Extrusion role", "The new extrusion role/type that is going to be used\n" + extrusion_role_types);
    new_def("last_extrusion_role", coString, "Last extrusion role", "The previously used extrusion role/type\nPossible Values:\n" + extrusion_role_types);
}

const CustomGcodeSpecificConfigDef custom_gcode_specific_config_def;

#undef new_def

uint64_t ModelConfig::s_last_timestamp = 1;

static Points to_points(const std::vector<Vec2d> &dpts)
{
    Points pts; pts.reserve(dpts.size());
    for (auto &v : dpts)
        pts.emplace_back( coord_t(scale_(v.x())), coord_t(scale_(v.y())) );
    return pts;
}

Points get_bed_shape(const DynamicPrintConfig &config)
{
    const auto *bed_shape_opt = config.opt<ConfigOptionPoints>("printable_area");
    if (!bed_shape_opt) {

        // Here, it is certain that the bed shape is missing, so an infinite one
        // has to be used, but still, the center of bed can be queried
        if (auto center_opt = config.opt<ConfigOptionPoint>("center"))
            return { scaled(center_opt->value) };

        return {};
    }

    return to_points(make_counter_clockwise(bed_shape_opt->values));
}

Points get_bed_shape(const PrintConfig &cfg)
{
    return to_points(make_counter_clockwise(cfg.printable_area.values));
}

Points get_bed_shape(const SLAPrinterConfig &cfg) { return to_points(make_counter_clockwise(cfg.printable_area.values)); }

Polygons get_bed_excluded_area(const PrintConfig& cfg)
{
    const Pointfs exclude_area_points = cfg.bed_exclude_area.values;

    Polygon exclude_poly;
    for (int i = 0; i < exclude_area_points.size(); i++) {
        auto pt = exclude_area_points[i];
        exclude_poly.points.emplace_back(scale_(pt.x()), scale_(pt.y()));
    }

    exclude_poly.make_counter_clockwise();

    return {exclude_poly};
}

Polygon get_bed_shape_with_excluded_area(const PrintConfig& cfg)
{
    Polygon bed_poly;
    bed_poly.points = get_bed_shape(cfg);

    Polygons exclude_polys = get_bed_excluded_area(cfg);
    auto tmp = diff({ bed_poly }, exclude_polys);
    if (!tmp.empty()) bed_poly = tmp[0];
    return bed_poly;
}
bool has_skirt(const DynamicPrintConfig& cfg)
{
    auto opt_skirt_height = cfg.option("skirt_height");
    auto opt_skirt_loops = cfg.option("skirt_loops");
    auto opt_draft_shield = cfg.option("draft_shield");
    return (opt_skirt_height && opt_skirt_height->getInt() > 0 && opt_skirt_loops && opt_skirt_loops->getInt() > 0)
        || (opt_draft_shield && opt_draft_shield->getInt() != dsDisabled);
}
float get_real_skirt_dist(const DynamicPrintConfig& cfg) {
    return has_skirt(cfg) ? cfg.opt_float("skirt_distance") : 0;
}
static bool is_XL_printer(const std::string& printer_notes)
{
    return boost::algorithm::contains(printer_notes, "PRINTER_VENDOR_PRUSA3D")
        && boost::algorithm::contains(printer_notes, "PRINTER_MODEL_XL");
}

bool is_XL_printer(const DynamicPrintConfig &cfg)
{
    auto *printer_notes = cfg.opt<ConfigOptionString>("printer_notes");
    return printer_notes && is_XL_printer(printer_notes->value);
}

bool is_XL_printer(const PrintConfig &cfg)
{
    return is_XL_printer(cfg.printer_notes.value);
}
} // namespace Slic3r

#include <cereal/types/polymorphic.hpp>
CEREAL_REGISTER_TYPE(Slic3r::DynamicPrintConfig)
CEREAL_REGISTER_POLYMORPHIC_RELATION(Slic3r::DynamicConfig, Slic3r::DynamicPrintConfig)
