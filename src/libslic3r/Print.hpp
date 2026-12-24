#ifndef slic3r_Print_hpp_
#define slic3r_Print_hpp_

#include "Fill/FillAdaptive.hpp"
#include "Fill/FillLightning.hpp"
#include "PrintBase.hpp"

#include "BoundingBox.hpp"
#include "ExtrusionEntityCollection.hpp"
#include "Flow.hpp"
#include "Point.hpp"
#include "Slicing.hpp"
#include "TriangleMeshSlicer.hpp"
#include "GCode/ToolOrdering.hpp"
#include "GCode/WipeTower.hpp"
#include "GCode/WipeTower2.hpp"
#include "NeoTower.hpp"  // NEOTKO_NEOTOWER_TAG
#include "GCode/ThumbnailData.hpp"
#include "GCode/GCodeProcessor.hpp"
#include "MultiMaterialSegmentation.hpp"
#include "MixedFilament.hpp"
#include "Feature/TextureBump/TextureBump.hpp" // NEOTKO_TEXTUREBUMP_TAG
#include "libslic3r.h"

#include <Eigen/Geometry>

#include <functional>
#include <set>
#include <unordered_map>
#include <vector>

#include "calib.hpp"

namespace Slic3r {

// NEOTKO_VNOZZLE_TAG — «Virtual nozzles»: the line width (mm) of `role` on `tool`, or 0 = keep the set
// width. Automatic adjustment on: Orca's auto width for the tool's PHYSICAL nozzle x its
// neotko_vnozzle_width_pct (never below 1.05x the layer height); the set widths are not read.
// Off (manual): `width_mm`, the set width in mm (0 if in %), is kept unless it is clearly meant for
// the declared nozzle (> 1.3x the physical one), then scaled by physical/declared.
// `where` names the caller for the VNOZZLE log channel. Virtual nozzles off => 0.
double neotko_vnozzle_width(const class PrintConfig& cfg, size_t tool, FlowRole role, double width_mm, double layer_height, const char* where);
// Width of the tool's «Base» process preset for `role` (neotko_vnozzle_ref_width, 6 per tool); 0 = none.
double neotko_vnozzle_ref_width(const class PrintConfig& cfg, size_t tool, FlowRole role);
// NEOTKO_VNOZZLE_TAG — 0-based physical tool whose nozzle sizes the width of `extruder_1based`.
// Physical filament: itself. Mixed (virtual) filament: its finest component head, because any of
// them may print it (a mix of a 0.2 and a 0.4 head must not get 0.4-wide lines on the 0.2).
size_t neotko_vnozzle_width_tool(const class Print& print, unsigned int extruder_1based);
// NEOTKO_VNOZZLE_TAG — `flow` of an imaginary layer (MultiPass / Sandwich / ColorStitch pass, and
// its walls) laid by tool `tool` (0-based): the automatic width of `role` on that tool (see
// neotko_vnozzle_width) times neotko_vnozzle_pass_pct, same height; a bridge is re-sized to the
// tool's nozzle. Off, or nothing changes => `flow` unchanged.
Flow neotko_vnozzle_pass_flow(const class PrintConfig& cfg, const Flow& flow, FlowRole role, size_t tool);

class GCode;
class Layer;
class ModelObject;
class ModelVolume;
class Print;
class PrintObject;
class SupportLayer;
// BBS
class TreeSupportData;
class TreeSupport;
class PresetCollection;
class PresetBundle;
struct NozzleFilamentRuleMismatch;
struct ExtrusionLayers;

#define MAX_OUTER_NOZZLE_DIAMETER   4
// BBS: move from PrintObjectSlice.cpp
struct VolumeSlices
{
    ObjectID                volume_id;
    std::vector<ExPolygons> slices;
};

struct groupedVolumeSlices
{
    int                     groupId = -1;
    std::vector<ObjectID>   volume_ids;
    ExPolygons              slices;
};

// Phase A local-Z dithering planner cache.
struct LocalZInterval
{
    size_t layer_id { 0 };
    double z_lo { 0.0 };
    double z_hi { 0.0 };
    double base_height { 0.0 };
    double sublayer_height { 0.0 };
    bool   has_mixed_paint { false };
    size_t first_sublayer_idx { 0 };
    size_t sublayer_count { 0 };
};

struct SubLayerPlan
{
    size_t layer_id { 0 };
    size_t pass_index { 0 };
    bool   split_interval { false };
    double z_lo { 0.0 };
    double z_hi { 0.0 };
    double print_z { 0.0 };
    double flow_height { 0.0 };
    size_t dependency_group { 0 };
    size_t dependency_order { 0 };
    std::vector<ExPolygons> painted_masks_by_extruder;
    std::vector<ExPolygons> fixed_painted_masks_by_extruder;
    ExPolygons              base_masks;
    // Optional private extension (LocalZPrivateHooks.hpp): (mixed filament id, mask) pairs whose
    // walls are resolved per ring and per pass. Always empty without it.
    std::vector<std::pair<unsigned int, ExPolygons>> ring_masks;
};

enum SupportNecessaryType {
    NoNeedSupp=0,
    SharpTail,
    Cantilever,
    LargeOverhang,
};

namespace FillAdaptive {
    struct Octree;
    struct OctreeDeleter;
    using OctreePtr = std::unique_ptr<Octree, OctreeDeleter>;
};

namespace FillLightning {
    class Generator;
    struct GeneratorDeleter;
    using GeneratorPtr = std::unique_ptr<Generator, GeneratorDeleter>;
}; // namespace FillLightning

// Print step IDs for keeping track of the print state.
// The Print steps are applied in this order.
enum PrintStep {
    psWipeTower,
    // Ordering of the tools on PrintObjects for a multi-material print.
    // psToolOrdering is a synonym to psWipeTower, as the Wipe Tower calculates and modifies the ToolOrdering,
    // while if printing without the Wipe Tower, the ToolOrdering is calculated as well.
    psToolOrdering = psWipeTower,
    psSkirtBrim,
    // Last step before G-code export, after this step is finished, the initial extrusion path preview
    // should be refreshed.
    psSlicingFinished = psSkirtBrim,
    psGCodeExport,
    psConflictCheck,
    psCount
};

enum PrintObjectStep {
    posSlice, posPerimeters,posEstimateCurledExtrusions, posPrepareInfill,
    posInfill, posIroning, posSupportMaterial, posSimplifyPath, posSimplifySupportPath,
    // BBS
    posDetectOverhangsForLift,
    posSimplifyWall, posSimplifyInfill,
    posCount,
};

// A PrintRegion object represents a group of volumes to print
// sharing the same config (including the same assigned extruder(s))
class PrintRegion
{
public:
    PrintRegion() = default;
    PrintRegion(const PrintRegionConfig &config);
    PrintRegion(const PrintRegionConfig &config, const size_t config_hash, int print_object_region_id = -1) : m_config(config), m_config_hash(config_hash), m_print_object_region_id(print_object_region_id) {}
    PrintRegion(PrintRegionConfig &&config);
    PrintRegion(PrintRegionConfig &&config, const size_t config_hash, int print_object_region_id = -1) : m_config(std::move(config)), m_config_hash(config_hash), m_print_object_region_id(print_object_region_id) {}
    ~PrintRegion() = default;

// Methods NOT modifying the PrintRegion's state:
public:
    const PrintRegionConfig&    config() const throw() { return m_config; }
    size_t                      config_hash() const throw() { return m_config_hash; }
    // Identifier of this PrintRegion in the list of Print::m_print_regions.
    int                         print_region_id() const throw() { return m_print_region_id; }
    int                         print_object_region_id() const throw() { return m_print_object_region_id; }
	// 1-based extruder identifier for this region and role.
	unsigned int 				extruder(FlowRole role) const;
    Flow                        flow(const PrintObject &object, FlowRole role, double layer_height, bool first_layer = false) const;
    // Average diameter of nozzles participating on extruding this region.
    coordf_t                    nozzle_dmr_avg(const PrintConfig &print_config) const;
    // Average diameter of nozzles participating on extruding this region.
    coordf_t                    bridging_height_avg(const PrintConfig &print_config) const;

    // Collect 0-based extruder indices used to print this region's object.
	void                        collect_object_printing_extruders(const Print &print, std::vector<unsigned int> &object_extruders) const;
	static void                 collect_object_printing_extruders(const PrintConfig &print_config, const PrintRegionConfig &region_config, const bool has_brim, std::vector<unsigned int> &object_extruders);

// Methods modifying the PrintRegion's state:
public:
    void                        set_config(const PrintRegionConfig &config) { m_config = config; m_config_hash = m_config.hash(); }
    void                        set_config(PrintRegionConfig &&config) { m_config = std::move(config); m_config_hash = m_config.hash(); }
    void                        config_apply_only(const ConfigBase &other, const t_config_option_keys &keys, bool ignore_nonexistent = false)
                                        { m_config.apply_only(other, keys, ignore_nonexistent); m_config_hash = m_config.hash(); }
private:
    friend Print;
    friend void print_region_ref_inc(PrintRegion&);
    friend void print_region_ref_reset(PrintRegion&);
    friend int  print_region_ref_cnt(const PrintRegion&);

    PrintRegionConfig  m_config;
    size_t             m_config_hash;
    int                m_print_region_id { -1 };
    int                m_print_object_region_id { -1 };
    int                m_ref_cnt { 0 };
};

inline bool operator==(const PrintRegion &lhs, const PrintRegion &rhs) { return lhs.config_hash() == rhs.config_hash() && lhs.config() == rhs.config(); }
inline bool operator!=(const PrintRegion &lhs, const PrintRegion &rhs) { return ! (lhs == rhs); }

template<typename T>
class ConstVectorOfPtrsAdaptor {
public:
    // Returning a non-const pointer to const pointers to T.
    T * const *             begin() const { return m_data->data(); }
    T * const *             end()   const { return m_data->data() + m_data->size(); }
    const T*                front() const { return m_data->front(); }
    // BBS
    const T*                back()  const { return m_data->back(); }
    size_t                  size()  const { return m_data->size(); }
    bool                    empty() const { return m_data->empty(); }
    const T*                operator[](size_t i) const { return (*m_data)[i]; }
    const T*                at(size_t i) const { return m_data->at(i); }
    std::vector<const T*>   vector() const { return std::vector<const T*>(this->begin(), this->end()); }
protected:
    ConstVectorOfPtrsAdaptor(const std::vector<T*> *data) : m_data(data) {}
private:
    const std::vector<T*> *m_data;
};

typedef std::vector<Layer*>       LayerPtrs;
typedef std::vector<const Layer*> ConstLayerPtrs;
class ConstLayerPtrsAdaptor : public ConstVectorOfPtrsAdaptor<Layer> {
    friend PrintObject;
    ConstLayerPtrsAdaptor(const LayerPtrs *data) : ConstVectorOfPtrsAdaptor<Layer>(data) {}
};

typedef std::vector<SupportLayer*>        SupportLayerPtrs;
typedef std::vector<const SupportLayer*>  ConstSupportLayerPtrs;
class ConstSupportLayerPtrsAdaptor : public ConstVectorOfPtrsAdaptor<SupportLayer> {
    friend PrintObject;
    ConstSupportLayerPtrsAdaptor(const SupportLayerPtrs *data) : ConstVectorOfPtrsAdaptor<SupportLayer>(data) {}
};

// Single instance of a PrintObject.
// As multiple PrintObjects may be generated for a single ModelObject (their instances differ in rotation around Z),
// ModelObject's instancess will be distributed among these multiple PrintObjects.
struct PrintInstance
{
    // Parent PrintObject
    PrintObject 		*print_object;
    // Source ModelInstance of a ModelObject, for which this print_object was created.
	const ModelInstance *model_instance;
	// Shift of this instance's center into the world coordinates.
	Point 				 shift;
    
    BoundingBoxf3   get_bounding_box();
    Polygon get_convex_hull_2d();
    // SoftFever
    // 
    // instance id
    size_t               id;
    // Orca: unique id used by marlin/rrf cancel object feature
    size_t               unique_id;

    //BBS: instance_shift is too large because of multi-plate, apply without plate offset.
    Point shift_without_plate_offset() const;
};

typedef std::vector<PrintInstance> PrintInstances;

// NEOTKO_SUPPORTZONES_TAG s286 F2 — one support zone, sliced on its own.
// docs/FUTURE/SUPPORT_ZONES_PLAN.md §4 (a zone is a ModelVolume of type SUPPORT_ENFORCER plus its
// ModelConfigObject) and §5 T2 (why the union across volumes had to go).
//
// `model_volume` is the volume inside the Print's OWN copy of the model, which is where F3 will
// read the per-zone recipe from once PrintApply copies it over (§5 T3). Holding the pointer here
// costs nothing and saves a lookup by id later.
struct SupportZoneSlices
{
    // Priority = position in ModelObject::volumes, i.e. creation order, which is also the order the
    // object list shows and lets the user drag around. §6 F2 asks for a deterministic order that is
    // a business rule and not an implementation detail: this is it.
    size_t                 priority { 0 };
    const ModelVolume     *model_volume { nullptr };
    // NEOTKO_SUPPORTZONES_TAG s299 — el ángulo con el que se dibujó esta zona, en grados.
    //
    // 🔑 El freno del corredor dejó de ser un escalar global: cada zona baja al ángulo que pidió su
    // autor, y el desplazamiento permitido por capa se recalcula con el `dz` real de esa capa. Una
    // zona que no traiga ángulo propio (una malla ajena cargada a mano, o una de antes de s299) se
    // rellena con SUPPORT_ZONE_DEFAULT_LEAN_DEG al rebanar, así que aquí nunca hay un 0.
    double                 lean_deg { 0. };
    // NEOTKO_SUPPORTZONES_TAG s299c — el bloque ES la columna, no sólo el corredor por el que baja.
    //
    // 🔑 Sin esto, lo que desciende es el CONTACTO: se siembra donde el bloque toca superficie y esa
    // sección es la que baja, así que un pilar dibujado ancho salía estrecho — "falta medio objeto
    // en el slice". Con esto, cada capa aporta además la sección del bloque en esa capa.
    bool                   solid { false };
    // NEOTKO_SUPPORTZONES_TAG s299d — la zona sólo se posa en su tramo final, no en lo que pille.
    //
    // 🔑 Sin esto, una columna que cruza una pieza hueca se apoya en cada repisa interior por la
    // que pasa y genera su interfaz allí: los "techos dentro del objeto" que en realidad son suelos.
    bool                   land_only { false };
    // NEOTKO_SUPPORTZONES_TAG s344f — Choose: una PATA por tocón (trípode). Sin esto el motor
    // reparte la cabeza por cercanía y una punta pequeña cae entera en el tocón más cercano.
    bool                   legs { false };
    // Indexed by object layer, exactly like slice_support_volumes()'s output.
    std::vector<Polygons>  slices;
    // NEOTKO_SUPPORTZONES_TAG s300g — DÓNDE TERMINA EL BLOQUE POR ARRIBA. Una sola verdad.
    //
    // 🚨 Había dos consumidores calculándolo por su cuenta, los dos con el mismo error, y los dos
    // mintiendo: el contacto (`SupportAnnotations`) sembró 31 capas seguidas, y la semilla de
    // columna de s300f dio 300 de 300. El fallo era comparar `slices[i]` contra `slices[i+1]` a
    // secas: en un bloque INCLINADO cada capa deja borde que no estaba en la de arriba, así que el
    // diff nunca sale vacío y todo parece techo.
    //
    // 🔑 La corrección es restar la capa de arriba TRASLADADA por el desplazamiento del bloque
    // entre esas dos capas. En un tramo inclinado uniforme el resultado es vacío —que es lo
    // correcto: un lado inclinado no sujeta nada— y en el techo de verdad queda la banda.
    //
    // Se calcula una vez, al rebanar, y lo leen los dos. Si hay que volver a tocar el criterio, se
    // toca aquí y no en dos sitios que se separan sin avisar.
    std::vector<char>      roof_layer;
};

class PrintObjectRegions
{
public:
    // Bounding box of a ModelVolume transformed into the working space of a PrintObject, possibly
    // clipped by a layer range modifier.
    // Only Eigen types of Nx16 size are vectorized. This bounding box will not be vectorized.
    static_assert(sizeof(Eigen::AlignedBox<float, 3>) == 24, "Eigen::AlignedBox<float, 3> is not being vectorized, thus it does not need to be aligned");
    using BoundingBox = Eigen::AlignedBox<float, 3>;
    struct VolumeExtents {
        ObjectID             volume_id;
        BoundingBox          bbox;
    };

    struct VolumeRegion
    {
        // ID of the associated ModelVolume.
        const ModelVolume   *model_volume { nullptr };
        // Index of a parent VolumeRegion.
        int                  parent { -1 };
        // Pointer to PrintObjectRegions::all_regions, null for a negative volume.
        PrintRegion         *region { nullptr };
        // Pointer to VolumeExtents::bbox.
        const BoundingBox   *bbox { nullptr };
        // To speed up merging of same regions.
        const VolumeRegion  *prev_same_region { nullptr };
    };

    struct PaintedRegion
    {
        // 1-based extruder identifier.
        unsigned int     extruder_id;
        // Index of a parent VolumeRegion.
        int              parent { -1 };
        // Pointer to PrintObjectRegions::all_regions.
        PrintRegion     *region { nullptr };
        // NEOTKO 12-nov-2026 — Walls per colour on mixes. 0 = an ordinary painted region (the filament
        // extruder_id). Otherwise the MixedFilament state this region belongs to: the mix prints with
        // extruder_id on this layer, but with its OWN extra walls, apart from plain extruder_id paint.
        unsigned int     mix_state { 0 };
        // Extra walls added on top of the parent's wall_loops (kept so verify_update can rebuild the config).
        int              extra_walls { 0 };
    };

    struct LayerRangeRegions;

    struct FuzzySkinPaintedRegion
    {
        enum class ParentType { VolumeRegion, PaintedRegion };

        ParentType   parent_type { ParentType::VolumeRegion };
        // Index of a parent VolumeRegion or PaintedRegion.
        int          parent { -1 };
        // Pointer to PrintObjectRegions::all_regions.
        PrintRegion *region { nullptr };

        PrintRegion *parent_print_object_region(const LayerRangeRegions &layer_range) const;
        int          parent_print_object_region_id(const LayerRangeRegions &layer_range) const;
    };

    // One slice over the PrintObject (possibly the whole PrintObject) and a list of ModelVolumes and their bounding boxes
    // possibly clipped by the layer_height_range.
    struct LayerRangeRegions
    {
        t_layer_height_range        layer_height_range;
        // Config of the layer range, null if there is just a single range with no config override.
        // Config is owned by the associated ModelObject.
        const DynamicPrintConfig*   config { nullptr };
        // Volumes sorted by ModelVolume::id().
        std::vector<VolumeExtents>  volumes;

        // Sorted in the order of their source ModelVolumes, thus reflecting the order of region clipping, modifier overrides etc.
        std::vector<VolumeRegion>           volume_regions;
        std::vector<PaintedRegion>          painted_regions;
        std::vector<FuzzySkinPaintedRegion> fuzzy_skin_painted_regions;

        bool has_volume(const ObjectID id) const {
            auto it = lower_bound_by_predicate(this->volumes.begin(), this->volumes.end(), [id](const VolumeExtents &l) { return l.volume_id < id; });
            return it != this->volumes.end() && it->volume_id == id;
        }
    };

    std::vector<std::unique_ptr<PrintRegion>>   all_regions;
    std::vector<LayerRangeRegions>              layer_ranges;
    // Transformation of this ModelObject into one of the associated PrintObjects (all PrintObjects derived from a single modelObject differ by a Z rotation only).
    // This transformation is used to calculate VolumeExtents.
    Transform3d                                 trafo_bboxes;
    std::vector<ObjectID>                       cached_volume_ids;

    void ref_cnt_inc() { ++ m_ref_cnt; }
    void ref_cnt_dec() { if (-- m_ref_cnt == 0) delete this; }
    void clear() {
        all_regions.clear();
        layer_ranges.clear();
        cached_volume_ids.clear();
    }

private:
    friend class PrintObject;
    // Number of PrintObjects generated from the same ModelObject and sharing the regions.
    // ref_cnt could only be modified by the main thread, thus it does not need to be atomic.
    size_t                                      m_ref_cnt{ 0 };
};

// NEOTKO_SANDWICH_TAG — opaque declaration of the Sandwich pass-kind enum
// (full definition in SurfacePassKind.hpp). Fixed underlying type → complete
// type here, so MultiPassSubLayer::effect can be declared without the heavy
// ColorStitch.hpp include. 1 == SurfacePassKind::Solid.
enum class SurfacePassKind : int;

// NEOTKO_MULTIPASS_TAG_START — Virtual sublayer for MultiPass / Sandwich Z-stacking.
// Built by the Sandwich engine (Fill.cpp FASE 2) and consumed by the GCode
// dispatcher + NeoTower. One real layer expands into N single-tool sublayers,
// each at its own print_z. Ported as a data hook for NeoTower (the producer side
// lands with the Sandwich engine; until then the vector stays empty and NeoTower
// falls back to the plain real-layer path).
struct MultiPassSubLayer {
    coordf_t                  print_z    = 0.;                 // absolute Z of this sub-layer
    float                     height     = 0.f;                // extrusion height H_sub = H * ratio
    int                       tool_id    = 0;                  // 0-based physical extruder
    int                       pass_idx   = 0;                  // 0-based position in MultiPassConfig
    // NEOTKO_SANDWICH_TAG — effect kind of this pass (informational / debug).
    // A ColorStitch lámina is emitted as N separate single-tool bucket sublayers
    // (Fill.cpp FASE 2), so the GCode handler / ToolOrdering / NeoTower treat
    // every sublayer uniformly — exactly like a MultiPass pass — regardless of
    // `effect`. 1 == SurfacePassKind::Solid.
    SurfacePassKind           effect     = static_cast<SurfacePassKind>(1); // Solid
    ExtrusionRole             role       = erTopSolidInfill;   // role for ;TYPE: visualizer comment
    int                       speed_pct  = 100;                // M220 Sxx override (100 = no change)
    std::string               gcode_start;                     // injected before fills
    std::string               gcode_end;                       // injected after fills
    ExtrusionEntityCollection fills;          // infill paths — tool stored directly, no mm3 encoding
    ExtrusionEntityCollection perimeters;     // cloned+scaled perimeter paths (multipass_perimeter_override only)
    // NEOTKO_PATHBLEND_TAG — PathBlend ramp/cap as a sublayer.
    // pathblend_pass: -1 = not a PathBlend sublayer (Solid/ColorStitch — emitted flat by
    // the GCode handler); 0 = ramp (variable-Z), 1 = cap (Full only). When >= 0 the
    // handler routes `fills` through PathBlendEngine::apply_path() using `pathblend_blob`.
    int                       pathblend_pass = -1;
    std::string               pathblend_blob;
    // NEOTKO_PATHBLEND_TAG — s87 B-bands: actual nozzle Z at which the band prints.
    // print_z stays canonical (µm-stepped near nominal) so the wipe tower /
    // ToolOrdering treat bands as co-planar buckets of one layer; the dispatcher
    // substitutes real_extrude_z for the Z move when > 0. Default 0 = legacy.
    coordf_t                  real_extrude_z = 0.;
    // NEOTKO_MPSCHEDULER_TAG s282b — which painted island this sublayer belongs to
    // (the painter's slot tag). Feeds MultiPassScheduler::make_chain_key so two
    // sublayers of the same object+layer that sit on DISJOINT XY islands stop being
    // treated as one stacking chain. 0 = "no island info", which reproduces the
    // pre-s282b single-chain behaviour. See the make_chain_key comment for the
    // Assemble toolchange storm this fixes.
    int                       island_key = 0;
};
// NEOTKO_MULTIPASS_TAG_END

// 22-oct-2026 — Depth recipe (StickerDepth.cpp): máscara de sólido extra por capa (índice = capa
// del objeto) que prepare_infill() aplica como el «Surface depth». Vacía si nada usa profundidad.
std::vector<ExPolygons> optional_extra_solid_mask(const PrintObject& po);
// …y su pareja en el relleno: herramienta (0-based) de la receta de un color del sticker en una capa, o -1;
// y el paso que mueve el relleno sólido de cada capa a subcapas de su herramienta.
struct ColorStitchSticker;
int  optional_depth_tool_at(const PrintObject& po, const ColorStitchSticker& st, int color_idx,
                            double layer_print_z, double layer_height);
void optional_extra_sublayers(Layer& layer);
// 15-nov-2026 — Depth + Multipass: los trozos de receta (herramienta, mm) que caen en esta capa, de ABAJO a ARRIBA.
// Vacío si no hay receta aquí. Uno solo = capa entera; varios = pases finos (los usa Fill.cpp en las capas top).
std::vector<std::pair<int, double>> optional_depth_passes_at(const PrintObject& po, const ColorStitchSticker& st, int color_idx,
                                                            double layer_print_z, double layer_height);
// 4-nov-2026 — MixedFilament depth recipe (StickerDepth.cpp): rellena mixed_depth_zones() y devuelve la máscara
// de sólido extra por capa; y la herramienta que toca a un trozo de una capa (-1 = ninguna).
std::vector<ExPolygons> mixed_depth_prepare(PrintObject& po);
void mixed_depth_eat_perimeters(PrintObject& po);
int  mixed_depth_tool_for(const PrintObject& po, size_t layer_idx, const ExPolygon& piece);

class PrintObject : public PrintObjectBaseWithState<Print, PrintObjectStep, posCount>
{
private: // Prevents erroneous use by other classes.
    typedef PrintObjectBaseWithState<Print, PrintObjectStep, posCount> Inherited;

public:
    // Size of an object: XYZ in scaled coordinates. The size might not be quite snug in XY plane.
    const Vec3crd&               size() const			{ return m_size; }
    const PrintObjectConfig&     config() const         { return m_config; }
    void                         configBrimWidth(double m)      {m_config.brim_width.value = m; }
    ConstLayerPtrsAdaptor        layers() const         { return ConstLayerPtrsAdaptor(&m_layers); }
    ConstSupportLayerPtrsAdaptor support_layers() const { return ConstSupportLayerPtrsAdaptor(&m_support_layers); }
    const Transform3d&           trafo() const          { return m_trafo; }
    // Trafo with the center_offset() applied after the transformation, to center the object in XY before slicing.
    Transform3d                  trafo_centered() const
        { Transform3d t = this->trafo(); t.pretranslate(Vec3d(- unscale<double>(m_center_offset.x()), - unscale<double>(m_center_offset.y()), 0)); return t; }
    const PrintInstances&        instances() const      { return m_instances; }
    PrintInstances &instances() { return m_instances; }

    // NEOTKO_XVOL_CLIP_TAG (s210) — thin public passthrough for one specific
    // notice. Layer::make_fills (Fill.cpp) needs to raise a non-blocking
    // "painted zones from two assembled/boolean-overlapping volumes collided"
    // warning, but active_step_add_warning() itself is protected
    // (PrintObjectBaseWithState) — Layer is not a PrintObject member/friend.
    // Exposes only this one call instead of granting Layer broad friendship
    // onto PrintObject's protected surface.
    void push_gcode_overlap_warning(const std::string& message)
    {
        this->active_step_add_warning(PrintStateBase::WarningLevel::NON_CRITICAL, message,
                                       PrintStateBase::SlicingGcodeOverlap);
    }

    // NEOTKO_SUPPORTZONES_TAG s304 — hermano del de arriba, y por la misma razon:
    // PrintObjectSupportMaterial::generate() necesita avisar al usuario de que ha pedido
    // zonas de soporte pintadas con un estilo que no es Snug, y `active_step_add_warning()`
    // es protected. Un solo aviso, un solo passthrough, en vez de abrir la superficie entera.
    void push_support_zone_style_warning(const std::string &message)
    {
        this->active_step_add_warning(PrintStateBase::WarningLevel::NON_CRITICAL, message,
                                      PrintStateBase::SlicingDefaultNotification);
    }

    // Whoever will get a non-const pointer to PrintObject will be able to modify its layers.
    LayerPtrs&                   layers()               { return m_layers; }
    SupportLayerPtrs&            support_layers()       { return m_support_layers; }
    // NEOTKO_MULTIPASS_TAG — per-layer MultiPass/Sandwich sublayers (canonical
    // source consumed by NeoTower + the GCode dispatcher). Indexed by layer_idx.
    const std::vector<std::vector<MultiPassSubLayer>>& multipass_sublayers() const { return m_multipass_sublayers; }
    std::vector<std::vector<MultiPassSubLayer>>&       multipass_sublayers()       { return m_multipass_sublayers; }
    // 4-nov-2026 — MixedFilament depth recipe: por capa del objeto, cada zona con la herramienta (0-based) que le
    // toca por su distancia al top (o al bottom) más cercano. La rellena prepare_infill() (StickerDepth.cpp) y la
    // lee el relleno. Vacía si el objeto no usa la receta por profundidad.
    struct MixedDepthZone { int tool = -1; ExPolygons area; bool painted = false; };
    const std::vector<std::vector<MixedDepthZone>>& mixed_depth_zones() const { return m_mixed_depth_zones; }
    std::vector<std::vector<MixedDepthZone>>&       mixed_depth_zones()       { return m_mixed_depth_zones; }
    // 6-nov-2026 — ver m_mixed_paint_masks: Depth recipe distingue dos MF pintados que comparten filamento.
    const std::vector<std::map<unsigned int, ExPolygons>>& mixed_paint_masks() const { return m_mixed_paint_masks; }
    std::vector<std::map<unsigned int, ExPolygons>>&       mixed_paint_masks()       { return m_mixed_paint_masks; }
    // NEOTKO_MULTIPASS_MINLAYER_TAG — s276: painter slot tags whose Sandwich recipe had to
    // be collapsed on this layer because a band fell below the minimum printable height.
    // Indexed by layer_idx exactly like m_multipass_sublayers, so each fill thread only ever
    // writes its OWN layer's vector (no race, no mutex). Unioned into a single user-facing
    // warning at the end of PrintObject::infill().
    const std::vector<std::vector<int>>& minlayer_collapsed_slots() const { return m_minlayer_collapsed_slots; }
    std::vector<std::vector<int>>&       minlayer_collapsed_slots()       { return m_minlayer_collapsed_slots; }
    // NEOTKO_TEXTUREBUMP_TAG — Fase 3: precomputed, already slope-limited per-object tables, one
    // per distinct TextureBumpConfig actually in use (union of every PrintRegion's config and
    // every painted zone's config) -- see make_perimeters() in PrintObject.cpp. Consumed by
    // PerimeterGenerator::texture_bump_tables, set in LayerRegion::make_perimeters().
    const Feature::TextureBump::TextureBumpTableMap& texture_bump_tables() const { return m_texture_bump_tables; }
    Feature::TextureBump::TextureBumpTableMap&       texture_bump_tables()       { return m_texture_bump_tables; }
    // NEOTKO_GRAVITY_TAG s226 — Fase 3: this object's real floor (top of any OTHER object under
    // each layer), object-local, indexed by layer. Built ONCE per object in make_perimeters()
    // (single-threaded, after every object is sliced) and read by LayerRegion::make_perimeters()
    // to feed PerimeterGenerator::lower_slices, so a wall resting on a neighbour is not flagged
    // overhang. Empty vector unless Gravity is active. Derived geometry, never serialized.
    const std::vector<Polygons>& gravity_floor() const { return m_gravity_floor; }
    std::vector<Polygons>&       gravity_floor()       { return m_gravity_floor; }

    template<typename PolysType>
    static void remove_bridges_from_contacts(
        const Layer* lower_layer,
        const Layer* current_layer,
        float extrusion_width,
        PolysType* overhang_regions,
        float max_bridge_length = scale_(10),
        bool break_bridge=false,
        // Upstream Snapmaker 2.4.2: optional typed overhang list kept in sync with overhang_regions.
        std::vector<std::pair<ExPolygon, int>>* overhang_regions_with_type = nullptr);

    // Bounding box is used to align the object infill patterns, and to calculate attractor for the rear seam.
    // The bounding box may not be quite snug.
    BoundingBox                  bounding_box() const   { return BoundingBox(Point(- m_size.x() / 2, - m_size.y() / 2), Point(m_size.x() / 2, m_size.y() / 2)); }
    // Height is used for slicing, for sorting the objects by height for sequential printing and for checking vertical clearence in sequential print mode.
    // The height is snug.
    coord_t 				     height() const         { return m_size.z(); }
    double                      max_z() const         { return m_max_z; }
    // Centering offset of the sliced mesh from the scaled and rotated mesh of the model.
    const Point& 			     center_offset() const  { return m_center_offset; }

    // BBS
    void generate_support_preview();
    const std::vector<VolumeSlices>& firstLayerObjSlice() const { return firstLayerObjSliceByVolume; }
    std::vector<VolumeSlices>& firstLayerObjSliceMod() { return firstLayerObjSliceByVolume; }
    const std::vector<groupedVolumeSlices>& firstLayerObjGroups() const { return firstLayerObjSliceByGroups; }
    std::vector<groupedVolumeSlices>& firstLayerObjGroupsMod() { return firstLayerObjSliceByGroups; }

    bool                         has_brim() const       {
        return ((this->config().brim_type != btNoBrim && this->config().brim_width.value > 0.) || this->config().brim_type == btAutoBrim
            || (this->config().brim_type == btPainted && !this->model_object()->brim_points.empty()))
            && ! this->has_raft();
    }

    // BBS
    const ExtrusionEntityCollection& object_skirt() const {
        return m_skirt;
    }

    // This is the *total* layer count (including support layers)
    // this value is not supposed to be compared with Layer::id
    // since they have different semantics.
    size_t 			total_layer_count() const { return this->layer_count() + this->support_layer_count(); }
    size_t 			layer_count() const { return m_layers.size(); }
    void 			clear_layers();
    const Layer* 	get_layer(int idx) const { return m_layers[idx]; }
    Layer* 			get_layer(int idx) 		 { return m_layers[idx]; }
    // Get a layer exactly at print_z.
    const Layer*	get_layer_at_printz(coordf_t print_z) const;
    Layer*			get_layer_at_printz(coordf_t print_z);
    // Get a layer approximately at print_z.
    const Layer*	get_layer_at_printz(coordf_t print_z, coordf_t epsilon) const;
    Layer*			get_layer_at_printz(coordf_t print_z, coordf_t epsilon);
    int             get_layer_idx_get_printz(coordf_t print_z, coordf_t epsilon);
    // BBS
    const Layer*    get_layer_at_bottomz(coordf_t bottom_z, coordf_t epsilon) const;
    Layer*          get_layer_at_bottomz(coordf_t bottom_z, coordf_t epsilon);

    // Get the first layer approximately bellow print_z.
    const Layer*	get_first_layer_bellow_printz(coordf_t print_z, coordf_t epsilon) const;

    // print_z: top of the layer; slice_z: center of the layer.
    Layer*          add_layer(int id, coordf_t height, coordf_t print_z, coordf_t slice_z);

    // BBS
    SupportLayer* add_tree_support_layer(int id, coordf_t height, coordf_t print_z, coordf_t slice_z);
    std::shared_ptr<TreeSupportData> alloc_tree_support_preview_cache();
    void clear_tree_support_preview_cache() { m_tree_support_preview_cache.reset(); }
    const std::vector<LocalZInterval>& local_z_intervals() const { return m_local_z_intervals; }
    const std::vector<SubLayerPlan>&   local_z_sublayer_plan() const { return m_local_z_sublayer_plan; }
    void                                set_local_z_plan(std::vector<LocalZInterval> intervals, std::vector<SubLayerPlan> sublayers)
    {
        m_local_z_intervals = std::move(intervals);
        m_local_z_sublayer_plan = std::move(sublayers);
    }
    void                                clear_local_z_plan()
    {
        m_local_z_intervals.clear();
        m_local_z_sublayer_plan.clear();
    }

    size_t          support_layer_count() const { return m_support_layers.size(); }
    void            clear_support_layers();
    SupportLayer*   get_support_layer(int idx) { return idx<m_support_layers.size()? m_support_layers[idx]:nullptr; }
    const SupportLayer* get_support_layer_at_printz(coordf_t print_z, coordf_t epsilon) const;
    SupportLayer*   get_support_layer_at_printz(coordf_t print_z, coordf_t epsilon);
    SupportLayer*   add_support_layer(int id, int interface_id, coordf_t height, coordf_t print_z);
    SupportLayerPtrs::iterator insert_support_layer(SupportLayerPtrs::iterator pos, size_t id, size_t interface_id, coordf_t height, coordf_t print_z, coordf_t slice_z);

    // Initialize the layer_height_profile from the model_object's layer_height_profile, from model_object's layer height table, or from slicing parameters.
    // Returns true, if the layer_height_profile was changed.
    static bool     update_layer_height_profile(const ModelObject &model_object,
                                                const SlicingParameters &slicing_parameters,
                                                std::vector<coordf_t> &layer_height_profile,
                                                const PrintObject *print_object = nullptr);

    // Collect the slicing parameters, to be used by variable layer thickness algorithm,
    // by the interactive layer height editor and by the printing process itself.
    // The slicing parameters are dependent on various configuration values
    // (layer height, first layer height, raft settings, print nozzle diameter etc).
    const SlicingParameters&    slicing_parameters() const { return m_slicing_params; }
    // Orca: XYZ shrinkage compensation has introduced the const Vec3d &object_shrinkage_compensation parameter to the function below
    static SlicingParameters    slicing_parameters(const DynamicPrintConfig &full_config, const ModelObject &model_object, float object_max_z, const Vec3d &object_shrinkage_compensation);

    size_t                      num_printing_regions() const throw() { return m_shared_regions->all_regions.size(); }
    const PrintRegion&          printing_region(size_t idx) const throw() { return *m_shared_regions->all_regions[idx].get(); }
    //FIXME returing all possible regions before slicing, thus some of the regions may not be slicing at the end.
    std::vector<std::reference_wrapper<const PrintRegion>> all_regions() const;
    const PrintObjectRegions*   shared_regions() const throw() { return m_shared_regions; }

    bool                        has_support()           const { return m_config.enable_support || m_config.enforce_support_layers > 0; }
    bool                        has_raft()              const { return m_config.raft_layers > 0; }
    bool                        has_support_material()  const { return this->has_support() || this->has_raft(); }
    // Checks if the model object is painted using the multi-material painting gizmo.
    bool                        is_mm_painted()         const { return this->model_object()->is_mm_painted(); }
    // Checks if the model object is painted using the fuzzy skin painting gizmo.
    bool                        is_fuzzy_skin_painted() const { return this->model_object()->is_fuzzy_skin_painted(); }

    // returns 0-based indices of extruders used to print the object (without brim, support and other helper extrusions)
    std::vector<unsigned int>   object_extruders() const;

    // Called by make_perimeters()
    void slice();

    // Helpers to slice support enforcer / blocker meshes by the support generator.
    std::vector<Polygons>       slice_support_volumes(const ModelVolumeType model_volume_type) const;
    std::vector<Polygons>       slice_support_blockers() const { return this->slice_support_volumes(ModelVolumeType::SUPPORT_BLOCKER); }
    std::vector<Polygons>       slice_support_enforcers() const { return this->slice_support_volumes(ModelVolumeType::SUPPORT_ENFORCER); }

    // NEOTKO_SUPPORTZONES_TAG s286 F2 — T2: one stream per enforcer volume.
    // docs/FUTURE/SUPPORT_ZONES_PLAN.md §5 T2. slice_support_volumes() appends every volume of the
    // type and then union_()s the lot, so a plate with two blocks produces ONE shape and the
    // corridor of §4.2 ends up guided by the centroid of the union — which jumps the moment one
    // block starts or stops covering a layer. That is the degradation F0 documented and the reason
    // this variant exists: same slicing, no union across volumes, identity kept.
    std::vector<SupportZoneSlices> slice_support_enforcers_per_zone() const;
    // NEOTKO_SUPPORTZONES_TAG s343e — los SUPPORT_BLOCKER marcados como corte, unidos, por capa de
    // objeto. Vacío si no hay ninguno. Lo consume la resta final de PrintObjectSupportMaterial.
    std::vector<Polygons>          slice_support_cutters() const;

    // NEOTKO_SUPPORTZONES_TAG s286c F4 — el material por zona necesita que la identidad SOBREVIVA
    // hasta el toolpath, y hoy no lo hace: bottom_contact_layers_and_layer_support_areas() calcula
    // el área de cada zona por capa y la funde en `layer_support_areas`. A partir de ahí no queda
    // rastro de quién era quién, así que no hay forma de decidir con qué herramienta se extruye.
    //
    // 🔑 Se guarda POR FAMILIA, no por zona, y la distinción es la que hace barata la fase: la
    // fusión de s286b ya define familia = misma config, así que **dos materiales distintos son dos
    // familias distintas y sus áreas están particionadas por construcción**. El reparto exclusivo
    // que sobraba entre zonas iguales es justo el que hace falta aquí.
    struct SupportFamily
    {
        // Slots de filamento, 1..N. 0 = "como el objeto", que es lo que Orca ya entiende por 0 en
        // support_filament / support_interface_filament.
        int body_filament      { 0 };
        int interface_filament { 0 };
    };
    struct SupportFamilyAreas
    {
        std::vector<SupportFamily> families;
        // [capa de objeto][familia] — mismo índice de capa que `layer_support_areas`.
        std::vector<std::vector<Polygons>> areas;
        // print_z de cada capa de objeto, para que el lado del toolpath —que trabaja con capas de
        // SOPORTE, que no están sincronizadas con las del objeto— pueda encontrar la suya sin
        // conocer al PrintObject.
        std::vector<float> layer_print_z;
        // Con una sola familia no hay nada que repartir: el generador toma su camino de siempre y
        // el gcode sale idéntico al de hoy. Es la misma regla del §4.3 que dejó limpia la
        // regresión de s286b.
        bool trivial() const { return families.size() < 2; }
    };
    const SupportFamilyAreas& support_family_areas() const { return m_support_family_areas; }
    // Las áreas por familia en la capa de objeto más cercana a este print_z, o nullptr. El lado del
    // toolpath trabaja con capas de SOPORTE, que no están sincronizadas con las del objeto, así que
    // la búsqueda por z es suya y no del llamante.
    const std::vector<Polygons>* support_family_areas_at(float print_z) const;
    void  set_support_family_areas(SupportFamilyAreas &&a) const { m_support_family_areas = std::move(a); }

    // Helpers to project custom facets on slices
    void project_and_append_custom_facets(bool seam, EnforcerBlockerType type, std::vector<Polygons>& expolys, std::vector<std::pair<Vec3f,Vec3f>>* vertical_points=nullptr) const;

    //BBS
    BoundingBox get_first_layer_bbox(float& area, float& layer_height, std::string& name);
    void         get_certain_layers(float start, float end, std::vector<LayerPtrs> &out, std::vector<BoundingBox> &boundingbox_objects);
    Points       get_instances_shift_without_plate_offset();
    PrintObject* get_shared_object() const { return m_shared_object; }
    void         set_shared_object(PrintObject *object);
    void         clear_shared_object();
    void         copy_layers_from_shared_object();
    void         copy_layers_overhang_from_shared_object();

    // BBS: Boundingbox of the first layer
    BoundingBox                 firstLayerObjectBrimBoundingBox;

    // BBS: returns 1-based indices of extruders used to print the first layer wall of objects
    std::vector<int>            object_first_layer_wall_extruders;

    // SoftFever
    size_t get_id() const { return m_id; }
    void set_id(size_t id) { m_id = id; }

  private:
    // to be called from Print only.
    friend class Print;

	PrintObject(Print* print, ModelObject* model_object, const Transform3d& trafo, PrintInstances&& instances);
	~PrintObject();

    void                    config_apply(const ConfigBase &other, bool ignore_nonexistent = false) { m_config.apply(other, ignore_nonexistent); }
    void                    config_apply_only(const ConfigBase &other, const t_config_option_keys &keys, bool ignore_nonexistent = false) { m_config.apply_only(other, keys, ignore_nonexistent); }
    PrintBase::ApplyStatus  set_instances(PrintInstances &&instances);
    // Invalidates the step, and its depending steps in PrintObject and Print.
    bool                    invalidate_step(PrintObjectStep step);
    // Invalidates all PrintObject and Print steps.
    bool                    invalidate_all_steps();
    // Invalidate steps based on a set of parameters changed.
    // It may be called for both the PrintObjectConfig and PrintRegionConfig.
    bool                    invalidate_state_by_config_options(
        const ConfigOptionResolver &old_config, const ConfigOptionResolver &new_config, const std::vector<t_config_option_key> &opt_keys);
    // If ! m_slicing_params.valid, recalculate.
    void                    update_slicing_parameters();
    // NEOTKO_GRAVITY_TAG s363 — fija SlicingParameters::neotko_floating_bottom_z / neotko_land_top;
    // true si algo ha cambiado (el llamador invalida posSlice).
    bool                    neotko_set_stack_landing(double floating_bottom_z, bool land_top);

    static PrintObjectConfig object_config_from_model_object(const PrintObjectConfig &default_object_config, const ModelObject &object, size_t num_extruders);

private:
    // 🚨 `mutable` y con setter const a propósito: lo rellena el generador de soporte, que corre
    // dentro de un paso const desde fuera. Es caché derivada del modelo, no estado del objeto — la
    // misma figura que las cachés `mutable` del gizmo, y por el mismo motivo: calcularlo no cambia
    // nada de lo que el objeto es.
    mutable SupportFamilyAreas m_support_family_areas;

    void make_perimeters();
    void prepare_infill();
    void infill();
    void ironing();
    void generate_support_material();
    void estimate_curled_extrusions();
    void simplify_extrusion_path();

    void slice_volumes();
    //BBS
    ExPolygons _shrink_contour_holes(double contour_delta, double hole_delta, const ExPolygons& polys) const;
    // BBS
    void detect_overhangs_for_lift();
    void clear_overhangs_for_lift();

   void _transform_hole_to_polyholes();

    // Has any support (not counting the raft).
    void detect_surfaces_type();
    void process_external_surfaces();
    void discover_vertical_shells();
    // NeotkoLIBRE: build_infill_data_only = LibreMode, build the cubic octrees / lightning generator but no bridges.
    void bridge_over_infill(bool build_infill_data_only = false);
    void clip_fill_surfaces();
    void discover_horizontal_shells();
    // NEOTKO_PAINTERPRO_TAG (Idea A) — force solid infill under/over painted surfaces up to
    // mmu_segmented_region_surface_depth layers, using the mask captured during MMU segmentation.
    void apply_painted_surface_depth();
    // 22-oct-2026 — lo de dentro de apply_painted_surface_depth(), reutilizable: por capa, la máscara pasa
    // stInternal → stInternalSolid (lo ya sólido no se toca). Devuelve cuántas capa×región cambiaron.
    size_t reclassify_internal_as_solid(const std::vector<ExPolygons>& mask_per_layer);
    void combine_infill();
    void _generate_support_material();
    std::pair<FillAdaptive::OctreePtr, FillAdaptive::OctreePtr> prepare_adaptive_infill_data(
        const std::vector<std::pair<const Surface*, float>>& surfaces_w_bottom_z) const;
    FillLightning::GeneratorPtr prepare_lightning_infill_data();

    // BBS
    SupportNecessaryType is_support_necessary();

    // XYZ in scaled coordinates
    Vec3crd									m_size;
    double                                  m_max_z;
    PrintObjectConfig                       m_config;
    // Translation in Z + Rotation + Scaling / Mirroring.
    Transform3d                             m_trafo = Transform3d::Identity();
    // Slic3r::Point objects in scaled G-code coordinates
    std::vector<PrintInstance>              m_instances;
    // The mesh is being centered before thrown to Clipper, so that the Clipper's fixed coordinates require less bits.
    // This is the adjustment of the  the Object's coordinate system towards PrintObject's coordinate system.
    Point                                   m_center_offset;

    // Object split into layer ranges and regions with their associated configurations.
    // Shared among PrintObjects created for the same ModelObject.
    PrintObjectRegions                     *m_shared_regions { nullptr };

    SlicingParameters                       m_slicing_params;
    LayerPtrs                               m_layers;
    SupportLayerPtrs                        m_support_layers;
    // NEOTKO_MULTIPASS_TAG — MultiPass/Sandwich sublayers, indexed by layer_idx.
    // Populated by the Sandwich engine; empty until that lands (NeoTower then
    // sees no sublayer events and uses the plain real-layer path).
    std::vector<std::vector<MultiPassSubLayer>> m_multipass_sublayers;
    // 4-nov-2026 — see mixed_depth_zones() accessors above.
    std::vector<std::vector<MixedDepthZone>>    m_mixed_depth_zones;
    // NEOTKO_MULTIPASS_MINLAYER_TAG — see minlayer_collapsed_slots() accessors above.
    std::vector<std::vector<int>>               m_minlayer_collapsed_slots;
    // NEOTKO_TEXTUREBUMP_TAG — see texture_bump_tables() accessors above.
    Feature::TextureBump::TextureBumpTableMap   m_texture_bump_tables;
    // NEOTKO_GRAVITY_TAG s226 — see gravity_floor() accessors above. Rebuilt each make_perimeters().
    std::vector<Polygons>                       m_gravity_floor;
    std::vector<LocalZInterval>             m_local_z_intervals;
    std::vector<SubLayerPlan>               m_local_z_sublayer_plan;
    // BBS
    std::shared_ptr<TreeSupportData>        m_tree_support_preview_cache;

    // this is set to true when LayerRegion->slices is split in top/internal/bottom
    // so that next call to make_perimeters() performs a union() before computing loops
    bool                    				m_typed_slices = false;

    std::pair<FillAdaptive::OctreePtr, FillAdaptive::OctreePtr> m_adaptive_fill_octrees;
    FillLightning::GeneratorPtr m_lightning_generator;

    std::vector < VolumeSlices >            firstLayerObjSliceByVolume;
    std::vector<groupedVolumeSlices>        firstLayerObjSliceByGroups;

    // NEOTKO_PAINTERPRO_TAG (Idea A) — one entry per layer: painted top/bottom silhouette
    // projected up to mmu_segmented_region_surface_depth layers into the object. Filled during
    // MMU segmentation (posSlice), consumed by apply_painted_surface_depth() (posPrepareInfill).
    std::vector<ExPolygons>                 m_painted_depth_solid_mask;
    // 6-nov-2026 — huella por capa de cada MixedFilament PINTADO (id 1-based), ANTES de partirse en físicos.
    std::vector<std::map<unsigned int, ExPolygons>> m_mixed_paint_masks;

    // BBS: per object skirt
    ExtrusionEntityCollection               m_skirt;

    PrintObject*                            m_shared_object{ nullptr };

    
    // SoftFever
    // 
    // object id
    size_t               m_id;
    void apply_conical_overhang();

 public:
    //BBS: When printing multi-material objects, this settings will make slicer to clip the overlapping object parts one by the other.
    //(2nd part will be clipped by the 1st, 3rd part will be clipped by the 1st and 2nd etc).
    // This was a per-object setting and now we default enable it.
    static bool clip_multipart_objects;
    static bool infill_only_where_needed;
};

struct FakeWipeTower
{
    // generate fake extrusion
    Vec2f pos;
    float width;
    float height;
    float layer_height;
    float depth;
    std::vector<std::pair<float, float>> z_and_depth_pairs;
    float brim_width;
    float rotation_angle;
    float cone_angle;
    Vec2d plate_origin;
    Vec2f rib_offset{0.f, 0.f};   // Upstream Snapmaker 2.4.1 (rib wall)
    std::map<float, Polylines> outer_wall;

    void set_fake_extrusion_data(Vec2f p, float w, float h, float lh, float d, float bd, Vec2d o)
    {
        pos          = p;
        width        = w;
        height       = h;
        layer_height = lh;
        depth        = d;
        brim_width   = bd;
        plate_origin = o;
    }
    void set_fake_extrusion_data(const Vec2f& p, float w, float h, float lh, float d, const std::vector<std::pair<float, float>>& zad, float bd, float ra, float ca, const Vec2d& o)
    {
        pos = p;
        width = w;
        height = h;
        layer_height = lh;
        depth = d;
        z_and_depth_pairs = zad;
        brim_width = bd;
        rotation_angle = ra;
        cone_angle = ca;
        plate_origin = o;
    }
    void set_pos(Vec2f p) { pos = p + rib_offset; }
    void set_pos_and_rotation(const Vec2f& p, float rotation) { pos = p; rotation_angle = rotation; }

    std::vector<ExtrusionPaths> getFakeExtrusionPathsFromWipeTower() const
    {
        int   d         = scale_(depth);
        int   w         = scale_(width);
        int   bd        = scale_(brim_width);
        Point minCorner = {scale_(pos.x()), scale_(pos.y())};
        Point maxCorner = {minCorner.x() + w, minCorner.y() + d};

        std::vector<ExtrusionPaths> paths;
        for (float h = 0.f; h < height; h += layer_height) {
            ExtrusionPath path(ExtrusionRole::erWipeTower, 0.0, 0.0, layer_height);
            path.polyline = {minCorner, {maxCorner.x(), minCorner.y()}, maxCorner, {minCorner.x(), maxCorner.y()}, minCorner};
            paths.push_back({path});

            if (h == 0.f) { // add brim
                ExtrusionPath fakeBrim(ExtrusionRole::erBrim, 0.0, 0.0, layer_height);
                Point         wtbminCorner = {minCorner - Point{bd, bd}};
                Point         wtbmaxCorner = {maxCorner + Point{bd, bd}};
                fakeBrim.polyline          = {wtbminCorner, {wtbmaxCorner.x(), wtbminCorner.y()}, wtbmaxCorner, {wtbminCorner.x(), wtbmaxCorner.y()}, wtbminCorner};
                paths.back().push_back(fakeBrim);
            }
        }
        return paths;
    }

    std::vector<ExtrusionPaths> getFakeExtrusionPathsFromWipeTower2() const;

    ExtrusionLayers getTrueExtrusionLayersFromWipeTower() const;
};

struct WipeTowerData
{
    struct WipeTowerMeshData
    {
        Polygon bottom;
        TriangleMesh real_wipe_tower_mesh;
        TriangleMesh real_brim_mesh;
    };
    // Following section will be consumed by the GCodeGenerator.
    // Tool ordering of a non-sequential print has to be known to calculate the wipe tower.
    // Cache it here, so it does not need to be recalculated during the G-code generation.
    ToolOrdering                                         &tool_ordering;
    // Cache of tool changes per print layer.
    std::unique_ptr<std::vector<WipeTower::ToolChangeResult>> priming;
    std::vector<std::vector<WipeTower::ToolChangeResult>> tool_changes;
    std::vector<std::vector<WipeTower::ToolChangeResult>> local_z_tool_changes;
    std::unique_ptr<WipeTower::ToolChangeResult>          final_purge;
    std::vector<float>                                    used_filament;
    int                                                   number_of_toolchanges;

    // Depth of the wipe tower to pass to GLCanvas3D for exact bounding box:
    float                                                 depth;
    std::vector<std::pair<float, float>>                  z_and_depth_pairs;
    std::vector<std::vector<WipeTower::box_coordinates>>  local_z_reserve_boxes;
    float                                                 brim_width;
    float                                                 height;
    BoundingBoxf bbx;
    Vec2f rib_offset;
    std::optional<WipeTowerMeshData> wipe_tower_mesh_data;

    void clear() {
        priming.reset(nullptr);
        tool_changes.clear();
        local_z_tool_changes.clear();
        final_purge.reset(nullptr);
        used_filament.clear();
        number_of_toolchanges = -1;
        depth = 0.f;
        local_z_reserve_boxes.clear();
        brim_width = 0.f;
        wipe_tower_mesh_data = std::nullopt;
    }

    void construct_mesh(float width, float depth, float height, 
        float brim_width, bool is_rib_wipe_tower, float rib_width, float rib_length, bool fillet_wall);

private:
	// Only allow the WipeTowerData to be instantiated internally by Print, 
	// as this WipeTowerData shares reference to Print::m_tool_ordering.
	friend class Print;
	WipeTowerData(ToolOrdering &tool_ordering) : tool_ordering(tool_ordering) { clear(); }
	WipeTowerData(const WipeTowerData & /* rhs */) = delete;
	WipeTowerData &operator=(const WipeTowerData & /* rhs */) = delete;
};

struct PrintStatistics
{
    PrintStatistics() { clear(); }
    std::string                     estimated_normal_print_time;
    std::string                     estimated_silent_print_time;
    double                          total_used_filament;
    double                          total_extruded_volume;
    double                          total_cost;
    int                             total_toolchanges;
    double                          total_weight;
    double                          total_wipe_tower_cost;
    double                          total_wipe_tower_filament;
    unsigned int                    initial_tool;
    std::map<size_t, double>        filament_stats;

    // Config with the filled in print statistics.
    DynamicConfig           config() const;
    // Config with the statistics keys populated with placeholder strings.
    static DynamicConfig    placeholders();
    // Replace the print statistics placeholders in the path.
    std::string             finalize_output_path(const std::string &path_in) const;

    void clear() {
        total_used_filament    = 0.;
        total_extruded_volume  = 0.;
        total_cost             = 0.;
        total_toolchanges      = 0;
        total_weight           = 0.;
        total_wipe_tower_cost  = 0.;
        total_wipe_tower_filament = 0.;
        initial_tool           = 0;
        filament_stats.clear();
    }
    static const std::string FilamentUsedG;
    static const std::string FilamentUsedGMask;
    static const std::string TotalFilamentUsedG;
    static const std::string TotalFilamentUsedGMask;
    static const std::string TotalFilamentUsedGValueMask;
    static const std::string FilamentUsedCm3;
    static const std::string FilamentUsedCm3Mask;
    static const std::string FilamentUsedMm;
    static const std::string FilamentUsedMmMask;
    static const std::string FilamentCost;
    static const std::string FilamentCostMask;
    static const std::string TotalFilamentCost;
    static const std::string TotalFilamentCostMask;
    static const std::string TotalFilamentCostValueMask;
    static const std::string TotalFilamentUsedWipeTower;
    static const std::string TotalFilamentUsedWipeTowerValueMask;
    
};

typedef std::vector<PrintObject*>       PrintObjectPtrs;
typedef std::vector<const PrintObject*> ConstPrintObjectPtrs;
class ConstPrintObjectPtrsAdaptor : public ConstVectorOfPtrsAdaptor<PrintObject> {
    friend Print;
    ConstPrintObjectPtrsAdaptor(const PrintObjectPtrs *data) : ConstVectorOfPtrsAdaptor<PrintObject>(data) {}
};

typedef std::vector<PrintRegion*>       PrintRegionPtrs;
/*
typedef std::vector<const PrintRegion*> ConstPrintRegionPtrs;
class ConstPrintRegionPtrsAdaptor : public ConstVectorOfPtrsAdaptor<PrintRegion> {
    friend Print;
    ConstPrintRegionPtrsAdaptor(const PrintRegionPtrs *data) : ConstVectorOfPtrsAdaptor<PrintRegion>(data) {}
};
*/

enum FilamentTempType {
    HighTemp=0,
    LowTemp,
    HighLowCompatible,
    Undefine
};
// The complete print tray with possibly multiple objects.
class Print : public PrintBaseWithState<PrintStep, psCount>
{
private: // Prevents erroneous use by other classes.
    typedef PrintBaseWithState<PrintStep, psCount> Inherited;
    // Bool indicates if supports of PrintObject are top-level contour.
    typedef std::pair<PrintObject *, bool>         PrintObjectInfo;

public:
    Print() = default;
	virtual ~Print() { this->clear(); }

	PrinterTechnology	technology() const noexcept override { return ptFFF; }

    // Methods, which change the state of Print / PrintObject / PrintRegion.
    // The following methods are synchronized with process() and export_gcode(),
    // so that process() and export_gcode() may be called from a background thread.
    // In case the following methods need to modify data processed by process() or export_gcode(),
    // a cancellation callback is executed to stop the background processing before the operation.
    void                clear() override;
    bool                empty() const override { return m_objects.empty(); }
    // List of existing PrintObject IDs, to remove notifications for non-existent IDs.
    std::vector<ObjectID> print_object_ids() const override;

    ApplyStatus         apply(const Model &model, DynamicPrintConfig config) override;

    void                process(long long *time_cost_with_cache = nullptr, bool use_cache = false) override;
    // Exports G-code into a file name based on the path_template, returns the file path of the generated G-code file.
    // If preview_data is not null, the preview_data is filled in for the G-code visualization (not used by the command line Slic3r).
    std::string         export_gcode(const std::string& path_template, GCodeProcessorResult* result, ThumbnailsGeneratorCallback thumbnail_cb = nullptr);
    //return 0 means successful
    int                 export_cached_data(const std::string& dir_path, bool with_space=false);
    int                 load_cached_data(const std::string& directory);

    // methods for handling state
    bool                is_step_done(PrintStep step) const { return Inherited::is_step_done(step); }
    // Returns true if an object step is done on all objects and there's at least one object.
    bool                is_step_done(PrintObjectStep step) const;
    // Returns true if the last step was finished with success.
    bool                finished() const override { return this->is_step_done(psGCodeExport); }

    bool                has_infinite_skirt() const;
    bool                has_skirt() const;
    bool                has_brim() const;
    //BBS
    bool                has_auto_brim() const    {
        return std::any_of(m_objects.begin(), m_objects.end(), [](PrintObject* object) { return object->config().brim_type == btAutoBrim; });
    }

    // Returns an empty string if valid, otherwise returns an error message.
    StringObjectException validate(StringObjectException *warning = nullptr, Polygons* collison_polygons = nullptr, std::vector<std::pair<Polygon, float>>* height_polygons = nullptr) const override;
    double              skirt_first_layer_height() const;
    Flow                brim_flow() const;
    Flow                skirt_flow() const;
    // NEOTKO_VNOZZLE_TAG — brim and skirt width for virtual nozzles (narrowest tool in use); no-op when off.
    void                neotko_vnozzle_first_layer_width(ConfigOptionFloatOrPercent &width, const char *where) const;

    std::vector<unsigned int> object_extruders() const;
    std::vector<unsigned int> support_material_extruders() const;
    std::vector<unsigned int> extruders(bool conside_custom_gcode = false) const;
    // On-demand evaluation vs filament_hot_bed_nozzles.json (calls extruders(true) once internally).
    void                filament_rule_mismatch_flags(NozzleFilamentRuleMismatch& out_nozzle_mismatch,
                                                     bool& out_gesp,
                                                     bool& out_pei_not_pla,
                                                     bool& out_pei_tpu,
                                                     const PresetBundle* preset_bundle = nullptr) const;
    
    double              max_allowed_layer_height() const;
    bool                has_support_material() const;
    // Make sure the background processing has no access to this model_object during this call!
    void                auto_assign_extruders(ModelObject* model_object) const;

    const PrintConfig&          config() const { return m_config; }
    const PrintObjectConfig&    default_object_config() const { return m_default_object_config; }
    const PrintRegionConfig& default_region_config() const { return m_default_region_config; }
    const MixedFilamentManager& mixed_filament_manager() const { return m_mixed_filament_mgr; }
    MixedFilamentManager&       mixed_filament_manager()       { return m_mixed_filament_mgr; }
    // NEOTKO_MIXEDFIL_SANDWICH_TAG — auto-generated sandwich profile id for objects
    // with "MixedFilament Object" mode enabled. Resolved once, single-threaded, at
    // the end of Print::apply() (resolve_mixed_filament_sandwich_profiles()); read
    // (never written) from the parallel Fill/slice phase. 0 = none/not applicable.
    int mixed_filament_sandwich_profile_id(const PrintObject* po) const {
        auto it = m_mixed_filament_sandwich_profile_id.find(po);
        return it == m_mixed_filament_sandwich_profile_id.end() ? 0 : it->second;
    }
    // 4-nov-2026 — receta por PROFUNDIDAD del MixedFilament Object (mixed_filament_depth_mode): bloques de capas
    // enteras de ABAJO a ARRIBA, el último toca la cara. Se resuelve en el mismo sitio que el perfil de arriba.
    // nullptr = el objeto no la usa (o no hay receta) y sigue con la receta plana.
    const std::vector<ColorStitchDepthBlock>* mixed_filament_depth_blocks(const PrintObject* po) const {
        auto it = m_mixed_filament_depth_blocks.find(po);
        return (it == m_mixed_filament_depth_blocks.end() || it->second.empty()) ? nullptr : &it->second;
    }
    // 6-nov-2026 — resumen de la Depth recipe por objeto, para la lista de MixedFilaments del panel Object & TD.
    struct MixedDepthSummary {
        unsigned int                        id = 0;          // 1-based (físico o MF)
        bool                                painted = false; // false = el MF del propio objeto
        std::string                         label;
        std::vector<ColorStitchDepthBlock>  blocks;          // abajo → arriba
        float                               delta_e = 0.f;
        float                               max_mm = 0.f;
        std::array<float, 3>                target { 0.f, 0.f, 0.f };   // sRGB 0..1
    };
    struct MixedDepthCacheEntry {
        std::vector<ColorStitchDepthBlock>  blocks;
        float                               delta_e = 0.f;
        std::array<float, 3>                target { 0.f, 0.f, 0.f };
    };
    const std::vector<MixedDepthSummary>* mixed_filament_depth_summary(const PrintObject* po) const {
        auto it = m_mixed_filament_depth_summary.find(po);
        return it == m_mixed_filament_depth_summary.end() ? nullptr : &it->second;
    }
    // 6-nov-2026 — profundidad por TD de lo PINTADO, por filamento (clave = id 1-based de region().extruder()).
    const std::map<unsigned int, std::vector<ColorStitchDepthBlock>>* mixed_filament_depth_painted(const PrintObject* po) const {
        auto it = m_mixed_filament_depth_painted.find(po);
        return it == m_mixed_filament_depth_painted.end() ? nullptr : &it->second;
    }
    ConstPrintObjectPtrsAdaptor objects() const { return ConstPrintObjectPtrsAdaptor(&m_objects); }
    // NEOTKO — "Remove Slice Cache": force every object (and this Print) to re-slice from scratch.
    // Print is a friend of PrintObject, so it can reach the otherwise-private per-object
    // invalidate_all_steps() that the GUI cannot call directly. Also drops each object's derived
    // tree-support preview cache. Call ONLY with the background slicing thread stopped. Returns
    // true if anything was actually invalidated.
    bool                        invalidate_all_object_steps();
    PrintObject*                get_object(size_t idx) { return const_cast<PrintObject*>(m_objects[idx]); }
    const PrintObject*          get_object(size_t idx) const { return m_objects[idx]; }
    // PrintObject by its ObjectID, to be used to uniquely bind slicing warnings to their source PrintObjects
    // in the notification center.
    const PrintObject*          get_object(ObjectID object_id) const {
        auto it = std::find_if(m_objects.begin(), m_objects.end(),
            [object_id](const PrintObject *obj) { return obj->id() == object_id; });
        return (it == m_objects.end()) ? nullptr : *it;
    }
    //BBS: Function to get m_brimMap;
    std::map<ObjectID, ExtrusionEntityCollection>&
        get_brimMap() { return m_brimMap; }

    // How many of PrintObject::copies() over all print objects are there?
    // If zero, then the print is empty and the print shall not be executed.
    unsigned int                num_object_instances() const;

    // For Perl bindings.
    PrintObjectPtrs&            objects_mutable() { return m_objects; }
    PrintRegionPtrs&            print_regions_mutable() { return m_print_regions; }
    std::vector<size_t>         layers_sorted_for_object(float start, float end, std::vector<LayerPtrs> &layers_of_objects, std::vector<BoundingBox> &boundingBox_for_objects, VecOfPoints& objects_instances_shift);
    const ExtrusionEntityCollection& skirt() const { return m_skirt; }
    // Convex hull of the 1st layer extrusions, for bed leveling and placing the initial purge line.
    // It encompasses the object extrusions, support extrusions, skirt, brim, wipe tower.
    // It does NOT encompass user extrusions generated by custom G-code,
    // therefore it does NOT encompass the initial purge line.
    // It does NOT encompass MMU/MMU2 starting (wipe) areas.
    const Polygon&                   first_layer_convex_hull() const { return m_first_layer_convex_hull; }

    const PrintStatistics&      print_statistics() const { return m_print_statistics; }
    PrintStatistics&            print_statistics() { return m_print_statistics; }

    // Wipe tower support.
    bool                        has_wipe_tower() const;
    const WipeTowerData&        wipe_tower_data(size_t filaments_cnt = 0) const;
    const ToolOrdering& 		tool_ordering() const { return m_tool_ordering; }

    bool                        enable_timelapse_print() const;

	std::string                 output_filename(const std::string &filename_base = std::string()) const override;

	std::string                 get_model_name() const;
	std::string                 get_plate_number_formatted() const;

    size_t                      num_print_regions() const throw() { return m_print_regions.size(); }
    const PrintRegion&          get_print_region(size_t idx) const  { return *m_print_regions[idx]; }
    const ToolOrdering&         get_tool_ordering() const { return m_wipe_tower_data.tool_ordering; }
    const FakeWipeTower& get_fake_wipe_tower() const { return m_fake_wipe_tower; }
    BoundingBoxf get_wipe_tower_bbx() const { return m_wipe_tower_data.bbx; }
    Vec2f get_rib_offset() const { return m_wipe_tower_data.rib_offset; }

    //BBS: plate's origin related functions
    void set_plate_origin(Vec3d origin) { m_origin = origin; }
    const Vec3d get_plate_origin() const { return m_origin; }
    //BBS: export gcode from previous gcode file from 3mf
    void set_gcode_file_ready();
    void set_gcode_file_invalidated();
    void export_gcode_from_previous_file(const std::string& file, GCodeProcessorResult* result, ThumbnailsGeneratorCallback thumbnail_cb = nullptr);
    //BBS: add modify_count logic
    int get_modified_count() const {return m_modified_count;}
    //BBS: add status for whether support used
    bool is_support_used() const {return m_support_used;}
    std::string get_conflict_string() const
    {
        std::string result;
        if (m_conflict_result) {
            result = "Found gcode path conflicts between object " + m_conflict_result.value()._objName1 + " and " + m_conflict_result.value()._objName2;
        }

        return result;
    }

    //BBS
    static StringObjectException sequential_print_clearance_valid(const Print &print, Polygons *polygons = nullptr, std::vector<std::pair<Polygon, float>>* height_polygons = nullptr);
    ConflictResultOpt            get_conflict_result() const { return m_conflict_result; }

    // Return 4 wipe tower corners in the world coordinates (shifted and rotated), including the wipe tower brim.
    Points first_layer_wipe_tower_corners(bool check_wipe_tower_existance=true) const;

    //SoftFever
    bool &is_BBL_printer() { return m_isBBLPrinter; }
    const bool is_BBL_printer() const { return m_isBBLPrinter; }
    CalibMode& calib_mode() { return m_calib_params.mode; }
    const CalibMode calib_mode() const { return m_calib_params.mode; }
    void set_calib_params(const Calib_Params& params);
    const Calib_Params& calib_params() const { return m_calib_params; }
    Vec2d translate_to_print_space(const Vec2d &point) const;
    // scaled point
    Vec2d translate_to_print_space(const Point &point) const;
    static FilamentTempType get_filament_temp_type(const std::string& filament_type);
    static int get_hrc_by_nozzle_type(const NozzleType& type);
    static bool check_multi_filaments_compatibility(const std::vector<std::string>& filament_types);
    // similar to check_multi_filaments_compatibility, but the input is int, and may be negative (means unset)
    static bool is_filaments_compatible(const std::vector<int>& types);
    // get the compatible filament type of a multi-material object
    // Rule:
    // 1. LowTemp+HighLowCompatible=LowTemp
    // 2. HighTemp++HighLowCompatible=HighTemp
    // 3. LowTemp+HighTemp+...=HighLowCompatible
    // Unset types are just ignored.
    static int get_compatible_filament_type(const std::set<int>& types);

    bool is_all_objects_are_short() const {
        return std::all_of(this->objects().begin(), this->objects().end(), [&](PrintObject* obj) { return obj->height() < scale_(this->config().nozzle_height.value); });
    }
    
    // Orca: Implement prusa's filament shrink compensation approach
    // Returns if all used filaments have same shrinkage compensations.
     bool has_same_shrinkage_compensations() const;
    // Returns scaling for each axis representing shrinkage compensations in each axis.
     Vec3d shrinkage_compensation() const;

    std::tuple<float, float> object_skirt_offset(double margin_height = 0) const;

protected:
    // Invalidates the step, and its depending steps in Print.
    bool                invalidate_step(PrintStep step);

private:
    //BBS
    static StringObjectException check_multi_filament_valid(const Print &print);

    bool                invalidate_state_by_config_options(const ConfigOptionResolver &new_config, const std::vector<t_config_option_key> &opt_keys);

    void                _make_skirt();
    void                _make_wipe_tower();
    void                finalize_first_layer_convex_hull();
    // NEOTKO_MIXEDFIL_SANDWICH_TAG — single-threaded, called once at the end of
    // apply(). See mixed_filament_sandwich_profile_id() above.
    void                resolve_mixed_filament_sandwich_profiles();

    // Islands of objects and their supports extruded at the 1st layer.
    Polygons            first_layer_islands() const;

    PrintConfig                             m_config;
    PrintObjectConfig                       m_default_object_config;
    PrintRegionConfig                       m_default_region_config;
    MixedFilamentManager                    m_mixed_filament_mgr;
    // NEOTKO_MIXEDFIL_SANDWICH_TAG — see mixed_filament_sandwich_profile_id() above.
    std::unordered_map<const PrintObject*, int> m_mixed_filament_sandwich_profile_id;
    // Content-hash (component_a/b + mix% + all 4 materials) -> profile id, so an
    // unchanged MixedFilament doesn't spawn a fresh SurfaceEffectProfile on every
    // apply() call. Persists across apply() calls (unlike the map above).
    std::unordered_map<std::string, int> m_mixed_filament_sandwich_profile_cache;
    // 4-nov-2026 — see mixed_filament_depth_blocks() above; the cache keys by content like the profile cache.
    std::unordered_map<const PrintObject*, std::vector<ColorStitchDepthBlock>> m_mixed_filament_depth_blocks;
    std::unordered_map<std::string, MixedDepthCacheEntry>                      m_mixed_filament_depth_cache;
    std::unordered_map<const PrintObject*, std::vector<MixedDepthSummary>>     m_mixed_filament_depth_summary;
    std::unordered_map<const PrintObject*, std::map<unsigned int, std::vector<ColorStitchDepthBlock>>> m_mixed_filament_depth_painted;
    PrintObjectPtrs                         m_objects;
    PrintRegionPtrs                         m_print_regions;
    
    //SoftFever
    bool m_isBBLPrinter;

    // Ordered collections of extrusion paths to build skirt loops and brim.
    ExtrusionEntityCollection               m_skirt;
    // BBS: collecting extrusion paths to build brim by objs
    std::map<ObjectID, ExtrusionEntityCollection>         m_brimMap;
    std::map<ObjectID, ExtrusionEntityCollection>         m_supportBrimMap;
    // Convex hull of the 1st layer extrusions.
    // It encompasses the object extrusions, support extrusions, skirt, brim, wipe tower.
    // It does NOT encompass user extrusions generated by custom G-code,
    // therefore it does NOT encompass the initial purge line.
    // It does NOT encompass MMU/MMU2 starting (wipe) areas.
    Polygon                                 m_first_layer_convex_hull;
    Points                                  m_skirt_convex_hull;

    // Following section will be consumed by the GCodeGenerator.
    ToolOrdering 							m_tool_ordering;
    WipeTowerData                           m_wipe_tower_data {m_tool_ordering};
    // NEOTKO_NEOTOWER_TAG_START
    std::unique_ptr<NeoTower>               m_neo_tower;
public:
    NeoTower*                               neo_tower() { return m_neo_tower.get(); }
private:
    // NEOTKO_NEOTOWER_TAG_END

    // Estimated print time, filament consumed.
    PrintStatistics                         m_print_statistics;
    bool                                    m_support_used {false};

    //BBS: plate's origin
    Vec3d   m_origin {Vec3d::Zero()};
    //BBS: modified_count
    int     m_modified_count {0};
    //BBS
    ConflictResultOpt m_conflict_result;
    FakeWipeTower     m_fake_wipe_tower;
    
    //SoftFever: calibration
    Calib_Params m_calib_params;

    // To allow GCode to set the Print's GCodeExport step status.
    friend class GCode;
    // Allow PrintObject to access m_mutex and m_cancel_callback.
    friend class PrintObject;

public:
    //BBS: this was a print config and now seems to be useless so we move it to here
    // ORCA: parameter below is now back to being a user option (min_skirt_length)
    //static float min_skirt_length;
};

// BBS: map print object with its first layer's first extruder (Upstream Snapmaker #1152: brim owner)
std::map<ObjectID, unsigned int> getObjectExtruderMap(const Print& print);


} /* slic3r_Print_hpp_ */

#endif
