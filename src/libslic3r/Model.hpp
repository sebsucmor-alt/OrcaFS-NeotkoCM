#ifndef slic3r_Model_hpp_
#define slic3r_Model_hpp_

#include "PaintStroke.hpp"   // NEOTKO_SURFACE_TAG (Wrap keeps the brush knobs)
#include "libslic3r.h"
#include "enum_bitmask.hpp"
#include "Geometry.hpp"
#include "ObjectID.hpp"
#include "Point.hpp"
#include "AppConfig.hpp"
#include "PrintConfig.hpp"
#include "Slicing.hpp"
#include "SLA/SupportPoint.hpp"
#include "SLA/Hollowing.hpp"
#include "BrimEarsPoint.hpp"
#include "TriangleMesh.hpp"
#include "CustomGCode.hpp"
#include "calib.hpp"
#include "enum_bitmask.hpp"
#include "TextConfiguration.hpp"
#include "EmbossShape.hpp"
#include "TriangleSelector.hpp"

//BBS: add bbs 3mf
#include "Format/bbs_3mf.hpp"
//BBS: add step
#include "Format/STEP.hpp"
//BBS: add stl
#include "Format/STL.hpp"
#include "Format/OBJ.hpp"

#include <array>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include <algorithm>
#include <functional>
#include <optional>

namespace cereal {
	class BinaryInputArchive;
	class BinaryOutputArchive;
	template <class T> void load_optional(BinaryInputArchive &ar, std::shared_ptr<const T> &ptr);
	template <class T> void save_optional(BinaryOutputArchive &ar, const std::shared_ptr<const T> &ptr);
	template <class T> void load_by_value(BinaryInputArchive &ar, T &obj);
	template <class T> void save_by_value(BinaryOutputArchive &ar, const T &obj);
}

namespace Slic3r {
enum class ConversionType;

class BuildVolume;
class Model;
class ModelInstance;
class ModelMaterial;
class ModelObject;
class ModelVolume;
class ModelWipeTower;
class Print;
class SLAPrint;
class TriangleSelector;
//BBS: add Preset
class Preset;
class BBLProject;

class KeyStore;

namespace UndoRedo {
	class StackImpl;
}

class ModelConfigObject : public ObjectBase, public ModelConfig
{
private:
	friend class cereal::access;
	friend class UndoRedo::StackImpl;
	friend class ModelObject;
	friend class ModelVolume;
	friend class ModelMaterial;

    // Constructors to be only called by derived classes.
    // Default constructor to assign a unique ID.
    explicit ModelConfigObject() = default;
    // Constructor with ignored int parameter to assign an invalid ID, to be replaced
    // by an existing ID copied from elsewhere.
    explicit ModelConfigObject(int) : ObjectBase(-1) {}
    // Copy constructor copies the ID.
	explicit ModelConfigObject(const ModelConfigObject &cfg) = default;
    // Move constructor copies the ID.
	explicit ModelConfigObject(ModelConfigObject &&cfg) = default;

    Timestamp          timestamp() const throw() override { return this->ModelConfig::timestamp(); }
    bool               object_id_and_timestamp_match(const ModelConfigObject &rhs) const throw() { return this->id() == rhs.id() && this->timestamp() == rhs.timestamp(); }

    // called by ModelObject::assign_copy()
	ModelConfigObject& operator=(const ModelConfigObject &rhs) = default;
    ModelConfigObject& operator=(ModelConfigObject &&rhs) = default;

    template<class Archive> void serialize(Archive &ar) {
        ar(cereal::base_class<ModelConfig>(this));
    }
};

namespace Internal {
	template<typename T>
	class StaticSerializationWrapper
	{
	public:
		StaticSerializationWrapper(T &wrap) : wrapped(wrap) {}
	private:
		friend class cereal::access;
		friend class UndoRedo::StackImpl;
		template<class Archive> void load(Archive &ar) { cereal::load_by_value(ar, wrapped); }
		template<class Archive> void save(Archive &ar) const { cereal::save_by_value(ar, wrapped); }
		T&	wrapped;
	};
}

typedef std::string t_model_material_id;
typedef std::string t_model_material_attribute;
typedef std::map<t_model_material_attribute, std::string> t_model_material_attributes;

typedef std::map<t_model_material_id, ModelMaterial*> ModelMaterialMap;
typedef std::vector<ModelObject*> ModelObjectPtrs;
typedef std::vector<ModelVolume*> ModelVolumePtrs;
typedef std::vector<ModelInstance*> ModelInstancePtrs;

#define OBJECTBASE_DERIVED_COPY_MOVE_CLONE(TYPE) \
    /* Copy a model, copy the IDs. The Print::apply() will call the TYPE::copy() method */ \
    /* to make a private copy for background processing. */ \
    static TYPE* new_copy(const TYPE &rhs)  { auto *ret = new TYPE(rhs); assert(ret->id() == rhs.id()); return ret; } \
    static TYPE* new_copy(TYPE &&rhs)       { auto *ret = new TYPE(std::move(rhs)); assert(ret->id() == rhs.id()); return ret; } \
    static TYPE  make_copy(const TYPE &rhs) { TYPE ret(rhs); assert(ret.id() == rhs.id()); return ret; } \
    static TYPE  make_copy(TYPE &&rhs)      { TYPE ret(std::move(rhs)); assert(ret.id() == rhs.id()); return ret; } \
    TYPE&        assign_copy(const TYPE &rhs); \
    TYPE&        assign_copy(TYPE &&rhs); \
    /* Copy a TYPE, generate new IDs. The front end will use this call. */ \
    static TYPE* new_clone(const TYPE &rhs) { \
        /* Default constructor assigning an invalid ID. */ \
        auto obj = new TYPE(-1); \
        obj->assign_clone(rhs); \
        assert(obj->id().valid() && obj->id() != rhs.id()); \
        return obj; \
	} \
    TYPE         make_clone(const TYPE &rhs) { \
        /* Default constructor assigning an invalid ID. */ \
        TYPE obj(-1); \
        obj.assign_clone(rhs); \
        assert(obj.id().valid() && obj.id() != rhs.id()); \
        return obj; \
    } \
    TYPE&        assign_clone(const TYPE &rhs) { \
        this->assign_copy(rhs); \
        assert(this->id().valid() && this->id() == rhs.id()); \
        this->assign_new_unique_ids_recursive(); \
        assert(this->id().valid() && this->id() != rhs.id()); \
		return *this; \
    }

// Material, which may be shared across multiple ModelObjects of a single Model.
class ModelMaterial final : public ObjectBase
{
public:
    // Attributes are defined by the AMF file format, but they don't seem to be used by Slic3r for any purpose.
    t_model_material_attributes attributes;
    // Dynamic configuration storage for the object specific configuration values, overriding the global configuration.
    ModelConfigObject config;

    Model* get_model() const { return m_model; }
    void apply(const t_model_material_attributes &attributes)
        { this->attributes.insert(attributes.begin(), attributes.end()); }

private:
    // Parent, owning this material.
    Model *m_model;

    // To be accessed by the Model.
    friend class Model;
	// Constructor, which assigns a new unique ID to the material and to its config.
	ModelMaterial(Model *model) : m_model(model) { assert(this->id().valid()); }
	// Copy constructor copies the IDs of the ModelMaterial and its config, and m_model!
	ModelMaterial(const ModelMaterial &rhs) = default;
	void set_model(Model *model) { m_model = model; }
	void set_new_unique_id() { ObjectBase::set_new_unique_id(); this->config.set_new_unique_id(); }

	// To be accessed by the serialization and Undo/Redo code.
	friend class cereal::access;
	friend class UndoRedo::StackImpl;
	// Create an object for deserialization, don't allocate IDs for ModelMaterial and its config.
	ModelMaterial() : ObjectBase(-1), config(-1), m_model(nullptr) { assert(this->id().invalid()); assert(this->config.id().invalid()); }
	template<class Archive> void serialize(Archive &ar) {
		assert(this->id().invalid()); assert(this->config.id().invalid());
		Internal::StaticSerializationWrapper<ModelConfigObject> config_wrapper(config);
		ar(attributes, config_wrapper);
		// assert(this->id().valid()); assert(this->config.id().valid());
	}

	// Disabled methods.
	ModelMaterial(ModelMaterial &&rhs) = delete;
	ModelMaterial& operator=(const ModelMaterial &rhs) = delete;
    ModelMaterial& operator=(ModelMaterial &&rhs) = delete;
};

class LayerHeightProfile final : public ObjectWithTimestamp {
public:
    // Assign the content if the timestamp differs, don't assign an ObjectID.
    void assign(const LayerHeightProfile &rhs) { if (! this->timestamp_matches(rhs)) { m_data = rhs.m_data; this->copy_timestamp(rhs); } }
    void assign(LayerHeightProfile &&rhs) { if (! this->timestamp_matches(rhs)) { m_data = std::move(rhs.m_data); this->copy_timestamp(rhs); } }

    std::vector<coordf_t> get() const throw() { return m_data; }
    bool                  empty() const throw() { return m_data.empty(); }
    void                  set(const std::vector<coordf_t> &data) { if (m_data != data) { m_data = data; this->touch(); } }
    void                  set(std::vector<coordf_t> &&data) { if (m_data != data) { m_data = std::move(data); this->touch(); } }
    void                  clear() { m_data.clear(); this->touch(); }

    template<class Archive> void serialize(Archive &ar)
    {
        ar(cereal::base_class<ObjectWithTimestamp>(this), m_data);
    }

private:
    // Constructors to be only called by derived classes.
    // Default constructor to assign a unique ID.
    explicit LayerHeightProfile() = default;
    // Constructor with ignored int parameter to assign an invalid ID, to be replaced
    // by an existing ID copied from elsewhere.
    explicit LayerHeightProfile(int) : ObjectWithTimestamp(-1) {}
    // Copy constructor copies the ID.
    explicit LayerHeightProfile(const LayerHeightProfile &rhs) = default;
    // Move constructor copies the ID.
    explicit LayerHeightProfile(LayerHeightProfile &&rhs) = default;

    // called by ModelObject::assign_copy()
    LayerHeightProfile& operator=(const LayerHeightProfile &rhs) = default;
    LayerHeightProfile& operator=(LayerHeightProfile &&rhs) = default;

    std::vector<coordf_t> m_data;

    // to access set_new_unique_id() when copy / pasting an object
    friend class ModelObject;
};

enum class CutMode : int {
    cutPlanar,
    cutTongueAndGroove
};

enum class CutConnectorType : int {
    Plug
    , Dowel
    , Snap
    , Undef
};

enum class CutConnectorStyle : int {
    Prism
    , Frustum
    , Undef
    //,Claw
};

enum class CutConnectorShape : int {
    Triangle
    , Square
    , Hexagon
    , Circle
    , Undef
    //,D-shape
};
struct CutConnectorParas
{
    float snap_space_proportion{0.3};
    float snap_bulge_proportion{0.15};
};

struct CutConnectorAttributes
{
    CutConnectorType    type{ CutConnectorType::Plug };
    CutConnectorStyle   style{ CutConnectorStyle::Prism };
    CutConnectorShape   shape{ CutConnectorShape::Circle };

    CutConnectorAttributes() {}

    CutConnectorAttributes(CutConnectorType t, CutConnectorStyle st, CutConnectorShape sh)
        : type(t), style(st), shape(sh)
    {}

    CutConnectorAttributes(const CutConnectorAttributes& rhs) :
        CutConnectorAttributes(rhs.type, rhs.style, rhs.shape) {}

    bool operator==(const CutConnectorAttributes& other) const;

    bool operator!=(const CutConnectorAttributes& other) const { return !(other == (*this)); }

    bool operator<(const CutConnectorAttributes& other) const {
        return   this->type <  other.type ||
                (this->type == other.type && this->style <  other.style) ||
                (this->type == other.type && this->style == other.style && this->shape < other.shape);
    }

    template<class Archive> inline void serialize(Archive& ar) {
        ar(type, style, shape);
    }
};

struct CutConnector
{
    Vec3d pos;
    Transform3d rotation_m;
    float radius;
    float height;
    float radius_tolerance;// [0.f : 1.f]
    float height_tolerance;// [0.f : 1.f]
    float z_angle {0.f};
    CutConnectorAttributes attribs;

    CutConnector()
        : pos(Vec3d::Zero()), rotation_m(Transform3d::Identity()), radius(5.f), height(10.f), radius_tolerance(0.f), height_tolerance(0.1f), z_angle(0.f)
    {}

    CutConnector(Vec3d p, Transform3d rot, float r, float h, float rt, float ht, float za, CutConnectorAttributes attributes)
        : pos(p), rotation_m(rot), radius(r), height(h), radius_tolerance(rt), height_tolerance(ht), z_angle(za), attribs(attributes)
    {}

    CutConnector(const CutConnector& rhs) :
        CutConnector(rhs.pos, rhs.rotation_m, rhs.radius, rhs.height, rhs.radius_tolerance, rhs.height_tolerance, rhs.z_angle, rhs.attribs) {}

    bool operator==(const CutConnector& other) const;

    bool operator!=(const CutConnector& other) const { return !(other == (*this)); }

    template<class Archive> inline void serialize(Archive& ar) {
        ar(pos, rotation_m, radius, height, radius_tolerance, height_tolerance, z_angle, attribs);
    }
};

using CutConnectors = std::vector<CutConnector>;


// Declared outside of ModelVolume, so it could be forward declared.
enum class ModelVolumeType : int {
    INVALID = -1,
    MODEL_PART = 0,
    NEGATIVE_VOLUME,
    PARAMETER_MODIFIER,
    SUPPORT_BLOCKER,
    SUPPORT_ENFORCER,
};

// NEOTKO_SVGDECAL_TAG — F3 (docs/WIP/SVG_DECALS_PROPAINTER_PLAN.md): a paint decal. An SVG card
// floating around the object, looking at it from one direction; Apply projects it onto the object
// and BAKES it into the colour paint (mmu_segmentation_facets), one filament per SVG colour zone.
// Unlike a Sandwich Sticker it is not resolved at slice time: the card is kept only to be moved
// and applied again. Everything is in the OBJECT frame (instance transform excluded), so cards
// follow the object when it is moved, rotated or scaled.
//
//   The card plane goes through `centre`, perpendicular to `dir` (unit, from the object towards
//   the viewer); `up` (unit, ⟂ dir) is its vertical. Card coordinates (u, v) are mm along
//   right = up × dir and up. The SVG (its own mm, Y up, as ColorStitch reads it) sits on the
//   card through (u, v) = lin * svg + off.
//   Ortho: rays parallel to -dir. Perspective: rays from the eye at centre + dir * eye_dist.
//   through = false: only the first surface each ray meets is painted; true: every one it crosses.
struct PaintDecalZone
{
    int      zone   = -1;     // index in ColorStitch::sticker_svg_zones(svg_data)
    uint32_t rgb    = 0;      // 0xRRGGBB of the SVG colour (mean for a gradient)
    int      state  = 1;      // filament / Mixed Filament id it paints with
    bool     hidden = false;  // transparent: not painted, shows what the SVG has under it

    template<class Archive> void serialize(Archive& ar) { ar(zone, rgb, state, hidden); }
    bool operator==(const PaintDecalZone& o) const { return zone == o.zone && rgb == o.rgb && state == o.state && hidden == o.hidden; }
    bool operator!=(const PaintDecalZone& o) const { return !(*this == o); }
};

// NEOTKO_SVGDECAL_TAG — parts: one shape of the SVG set apart from its colour. Only the parts the
// user changed are stored.
struct PaintDecalPart
{
    int      shape  = -1;     // index in ColorStitch::sticker_shapes_in_transform(svg_data)
    int      state  = -1;     // its own filament / Mixed Filament id; -1 = the one of its colour
    bool     hidden = false;  // off: transparent, like a colour with its eye off

    template<class Archive> void serialize(Archive& ar) { ar(shape, state, hidden); }
    bool operator==(const PaintDecalPart& o) const { return shape == o.shape && state == o.state && hidden == o.hidden; }
    bool operator!=(const PaintDecalPart& o) const { return !(*this == o); }
};

// What an SVG decal paints, as disjoint groups: group z (< number of zones) is colour z, and each
// part with its own filament adds one group after them, in the order of `parts`. A group's
// PaintDecalZone carries the filament it paints with (zone = its group index, hidden = not painted).
// shape_group[k] = group of shape k of the SVG, -1 = transparent.
struct PaintDecalGroups
{
    std::vector<PaintDecalZone> groups;
    std::vector<int>            shape_group;
};
PaintDecalGroups paint_decal_groups(const std::string& svg_data, const std::vector<PaintDecalZone>& zones,
                                    const std::vector<PaintDecalPart>& parts);

// NEOTKO_CLAY_TAG — Clay Tool (2_50): the decal raised over the surface as parts of their own, one
// per visible colour, instead of (or as well as) painting it. Built in the object frame by
// paint_clay_bake() (PaintClay.cpp) and added as normal parts named "Clay · <decal> · <colour>".
struct PaintDecalClay
{
    bool   on          = false;
    double height      = 0.4;    // mm
    int    profile     = 2;      // 0 Flat, 1 Chamfer, 2 Round, 3 Dome (clay::Profile)
    double falloff     = 0.6;    // mm, edge falloff (not Flat / Dome)
    bool   paint_under = false;  // also paint the colour under the part, so it melts in
    // Raised colours over an engraved one reach down to its floor (+0.1 mm), so they don't float once the
    // engrave is cut out.
    bool   anchor      = true;
    // Grow straight along the decal's view (a stamp): over grooves and sharp edges it copies them but
    // cannot fold. false = along the surface normals (the old way, folds over grooves).
    bool   straight    = true;
    // mm (gaussian); > 0 fills the dips and grooves under the part before raising it. 0 = off.
    double smooth_surface = 0.2;   // 0.1-0.3 rounds veins/edges under the decal softly (30-oct)
    // Straight only (advanced): growth follows the surface normal averaged over this radius, mm (0 = the view);
    // and the top stretches over depth jumps (rim -> socket) up to stretch mm, falling at stretch_slope (1 = 45°).
    double follow_surface = 0.;
    double stretch        = 0.;
    double stretch_slope  = 1.;
    // Straight: least thickness measured along the surface normal, mm (0 = off). Where the surface is seen
    // edge-on from the card, growing towards the view slides along the skin and leaves a sliver the slicer drops.
    double min_thick      = 0.42;
    int    smooth      = 20;     // passes smoothing the direction the top is raised along (bumps of the surface fade)
    // Height per colour group (index = the decal's group); <= 0 or missing = `height`.
    std::vector<double> group_height;
    // What each colour group does (index = group; missing = Raise). Engrave sinks it `height_of()` deep.
    enum Mode { Raise = 0, Engrave = 1, Off = 2 };
    std::vector<int> group_mode;
    // 3 (3-nov): frozen = its parts stay as they are (the decal is locked) and count as part of the
    // object: other decals' Clay grows on top of them. frozen_was_locked = the lock before freezing.
    bool frozen            = false;
    bool frozen_was_locked = false;

    double height_of(size_t group) const { return group < group_height.size() && group_height[group] > 0. ? group_height[group] : height; }
    Mode   mode_of(size_t group) const { return group < group_mode.size() && group_mode[group] >= 0 && group_mode[group] <= 2 ? Mode(group_mode[group]) : Raise; }

    template<class Archive> void serialize(Archive& ar) { ar(on, height, profile, falloff, paint_under, anchor, straight, smooth_surface, follow_surface, stretch, stretch_slope, min_thick, smooth, group_height, group_mode, frozen, frozen_was_locked); }
    bool operator==(const PaintDecalClay& o) const
    {
        return on == o.on && height == o.height && profile == o.profile && falloff == o.falloff && paint_under == o.paint_under && anchor == o.anchor && straight == o.straight && smooth_surface == o.smooth_surface &&
               follow_surface == o.follow_surface && stretch == o.stretch && stretch_slope == o.stretch_slope && min_thick == o.min_thick &&
               smooth == o.smooth && group_height == o.group_height && group_mode == o.group_mode &&
               frozen == o.frozen && frozen_was_locked == o.frozen_was_locked;
    }
    bool operator!=(const PaintDecalClay& o) const { return !(*this == o); }
};

// NEOTKO_SURFACE_TAG — On surface (2_50): a Line drawn click by click ON the object. Each click sits on
// the surface (object frame) with its normal; out / in are its Bezier handles (in = 0 for a corner). The
// dense curve is not stored: it is pasted again from the clicks (paint_surface_curve), so it follows
// the mesh even after a Remesh. Empty clicks = an ordinary decal projected from its view.
struct PaintSurfaceClick
{
    std::array<double, 3> p   { 0., 0., 0. };
    std::array<double, 3> n   { 0., 0., 1. };
    std::array<double, 3> out { 0., 0., 0. };
    std::array<double, 3> in  { 0., 0., 0. };
    template<class Archive> void serialize(Archive& ar) { ar(p[0], p[1], p[2], n[0], n[1], n[2], out[0], out[1], out[2], in[0], in[1], in[2]); }
    bool operator==(const PaintSurfaceClick& o) const { return p == o.p && n == o.n && out == o.out && in == o.in; }
};
struct PaintSurfacePath
{
    std::vector<PaintSurfaceClick> clicks;
    bool   closed = false;   // closed = a shape raised from its outline; open = a ribbon `width` wide
    double width  = 2.;      // mm, open lines
    // Wrap (Vector Brush): an open line whose width follows the brush knobs (taper, min width,
    // drops...), `width` = the brush Size in mm. false = Draw on surface (Vector), even width.
    bool           wrap = false;
    stroke::Params brush;
    bool   empty() const { return clicks.size() < 2; }
    template<class Archive> void serialize(Archive& ar)
    {
        ar(clicks, closed, width, wrap);
        int e = int(brush.engine), c = int(brush.curve), w = int(brush.width);
        ar(e, brush.size, brush.stream, c, brush.tin, brush.tout, brush.minw, brush.speed, brush.step, brush.simplify, w, brush.inertia, brush.drops);
        brush.engine = stroke::Engine(e); brush.curve = stroke::Curve(c); brush.width = stroke::Width(w);
    }
    bool operator==(const PaintSurfacePath& o) const { return clicks == o.clicks && closed == o.closed && width == o.width && wrap == o.wrap && brush == o.brush; }
    bool operator!=(const PaintSurfacePath& o) const { return !(*this == o); }
};

struct PaintDecal
{
    std::string           name;
    std::string           svg_data;            // cleaned SVG (ColorStitch::svg_flatten_for_sticker)
    std::array<double, 3> centre { 0., 0., 0. };
    std::array<double, 3> dir    { 0., 0., 1. };
    std::array<double, 3> up     { 0., 1., 0. };
    bool                  perspective = false;
    double                eye_dist    = 0.;   // perspective only
    std::array<double, 4> lin { 1., 0., 0., 1. };   // row major 2x2
    std::array<double, 2> off { 0., 0. };
    bool                  through = false;
    double                through_depth = 0.;   // through only: paint at most this deep behind the first surface, mm (0 = all the way)
    std::vector<PaintDecalZone> zones;
    bool                  hidden = false;      // card not drawn, skipped by "Apply all"
    bool                  locked = false;      // cannot be edited or deleted
    // F4 — corner deform: homography (row major 3x3, last entry 1) in the SVG frame, from the SVG
    // as drawn to the SVG as placed on the card. Identity = no deform. Straight lines stay straight.
    std::array<double, 9> warp { 1., 0., 0., 0., 1., 0., 0., 0., 1. };
    // F5 — symmetry: bit 0 = mirror across the object's X plane, bit 1 = Y, bit 2 = Z, all through
    // the centre of the object's box. Copies are not stored: with_mirror_copies() makes them.
    int                   mirror = 0;
    bool                  mirror_readable = false;   // copies placed mirrored but not flipped (text)
    std::vector<PaintDecalPart> parts;                // shapes set apart from their colour
    PaintDecalClay        clay;                       // NEOTKO_CLAY_TAG
    PaintSurfacePath      surface;                    // NEOTKO_SURFACE_TAG

    // 4x4 projective map from an OBJECT-frame point p to the SVG frame: with h = M * [p; 1],
    // svg = (h.x / h.w, h.y / h.w), valid while h.w > 0 (in front of the eye). Row 2 is unused.
    Matrix4d object_to_svg() const;
    // A point of the SVG frame placed on the card, in the object frame.
    Vec3d svg_to_object(const Vec2d& svg) const;
    // The eye in the object frame (perspective), or a point far along dir (ortho).
    Vec3d eye_object() const;
    Matrix3d warp_matrix() const;
    // This decal followed by one mirrored copy per combination of its mirror planes (X, Y, XY...),
    // reflected through mirror_centre (object frame). A copy is an exact reflection: the SVG comes
    // out mirrored for one plane, turned for two.
    std::vector<PaintDecal> with_mirror_copies(const Vec3d& mirror_centre) const;

    template<class Archive> void serialize(Archive& ar)
    {
        ar(name, svg_data, centre[0], centre[1], centre[2], dir[0], dir[1], dir[2], up[0], up[1], up[2],
           perspective, eye_dist, lin[0], lin[1], lin[2], lin[3], off[0], off[1], through, through_depth, zones, hidden, locked);
        for (double& v : warp)
            ar(v);
        ar(mirror, mirror_readable, parts, clay, surface);
    }
    bool operator==(const PaintDecal& o) const
    {
        return name == o.name && svg_data == o.svg_data && centre == o.centre && dir == o.dir && up == o.up &&
               perspective == o.perspective && eye_dist == o.eye_dist && lin == o.lin && off == o.off &&
               through == o.through && through_depth == o.through_depth && zones == o.zones && hidden == o.hidden && locked == o.locked &&
               warp == o.warp && mirror == o.mirror && mirror_readable == o.mirror_readable && parts == o.parts &&
               clay == o.clay && surface == o.surface;
    }
    bool operator!=(const PaintDecal& o) const { return !(*this == o); }
};

// NEOTKO_SURFACE_AREA_TAG (23-nov) — a Surface Area: a zone picked from the painting (Effects > Pick area, trimmed
// with Keep / Remove inside) saved with the object, to use again later as the Effects zone or to repaint it in
// another filament. Stored as its own surface (the picked sub-facets, welded), in the OBJECT frame (an effect's Apply
// makes a new, re-centred part), and found again by distance on whichever model part lies under it.
struct PaintSurfaceArea
{
    std::string           name;
    int                   part = 0;      // hint: index among the object's model parts when saved / last found
    std::vector<float>    vertices;      // x y z per vertex, object frame
    std::vector<uint32_t> indices;       // 3 per triangle
    size_t triangles() const { return indices.size() / 3; }
    bool   empty() const { return indices.size() < 3; }
    template<class Archive> void serialize(Archive& ar) { ar(name, part, vertices, indices); }
    bool operator==(const PaintSurfaceArea& o) const { return name == o.name && part == o.part && vertices == o.vertices && indices == o.indices; }
    bool operator!=(const PaintSurfaceArea& o) const { return !(*this == o); }
};

// NEOTKO_SVGDECAL_TAG — F5: the object's symmetry for painting, shared by every decal (and later the
// brush): the mirror planes cross at `centre` (object frame) when custom_centre, else at the centre
// of the object's mesh box.
struct PaintSymmetry
{
    bool                  custom_centre = false;
    std::array<double, 3> centre { 0., 0., 0. };
    // F5b — brush symmetry: mirror planes of every brush stroke (bits as PaintDecal::mirror:
    // 1 = X, 2 = Y, 4 = Z), through the same centre as the decals.
    int                   brush = 0;

    template<class Archive> void serialize(Archive& ar) { ar(custom_centre, centre[0], centre[1], centre[2], brush); }
    bool operator==(const PaintSymmetry& o) const { return custom_centre == o.custom_centre && centre == o.centre && brush == o.brush; }
    bool operator!=(const PaintSymmetry& o) const { return !(*this == o); }
};

// The plane homography taking src[i] to dst[i] (4 points each, no three on a line), normalised
// so its last entry is 1. Identity when the system has no solution.
Matrix3d homography_from_quads(const std::array<Vec2d, 4>& src, const std::array<Vec2d, 4>& dst);

// NEOTKO_STICKER_TAG — "Sandwich Sticker": a 1-colour SVG shape placed on a flat
// top face of the object, carrying a Sandwich recipe (SurfaceEffectProfile id).
// Unlike painted facets (per-triangle, per-volume) a sticker is a 2D vector mask
// resolved at slice time; unlike GLGizmoSVG/Emboss it creates NO geometry — only
// a paint mask for the FASE 6c v2 footprint clipping in Fill.cpp.
// Frame: `transform` maps sticker-local mm coords (x, y, 0 — the SVG plane,
// shape centered at its own origin by NSVGUtils) into the OBJECT frame (the
// same frame ModelVolume::get_matrix() targets); instance/print placement is
// composed later via PrintObject::trafo_centered() (s161 lesson — NEVER trafo()).
// Pile order: index 0 = bottom of the pile, back() = topmost. On XY overlap the
// topmost sticker WINS (occludes, does not blend) — resolved top-down in Fill.cpp.
// s348 — MULTICOLOUR sticker: one entry per distinct fill colour of the SVG, each with
// its own recipe. `colors` empty ⇒ classic 1-colour sticker (whole SVG = `profile_id`).
// Shapes are matched to an entry by nearest `rgb` (0xRRGGBB), so the list survives
// small colour edits of the SVG. hidden/no-profile colours are transparent (not cut).
// 22-oct-2026 — un bloque de una receta por profundidad: `mm` de capas enteras de `tool` (0-based).
struct ColorStitchDepthBlock
{
    int   tool = 0;
    float mm   = 0.f;

    template<class Archive> void serialize(Archive& ar) { ar(tool, mm); }
    bool operator==(const ColorStitchDepthBlock& o) const { return tool == o.tool && mm == o.mm; }
    bool operator!=(const ColorStitchDepthBlock& o) const { return !(*this == o); }
};

struct ColorStitchStickerColor
{
    uint32_t rgb        = 0;      // 0xRRGGBB as read from the SVG fill
    int      profile_id = 0;      // SurfaceEffectProfile id (0 = unassigned ⇒ not cut)
    bool     hidden     = false;  // eye off ⇒ not cut, shows what's underneath
    // s349 — color con DEGRADADO del SVG impreso en BANDAS: una receta plana por banda, de t=0 a
    // t=1 a lo largo del degradado. Vacío = el color va entero con profile_id (como siempre).
    // Bandas vecinas con la misma receta comparten id. profile_id = la de la primera banda.
    std::vector<int> band_profiles;
    // s350 — ZONA del SVG a la que pertenece este color (índice en ColorStitch::sticker_svg_zones).
    // Con zona, cada forma va a SU entrada aunque dos colores se parezcan o un degradado tenga de
    // media el mismo color que un plano. -1 = sticker de antes de s350: se busca por RGB más cercano.
    int zone = -1;
    // 22-oct-2026 — receta por PROFUNDIDAD (solo la usa el sticker con depth_mode): capas enteras bajo la cara
    // vista, de ABAJO a ARRIBA, en mm. Vacía = este color no tiene receta de profundidad (va con profile_id).
    std::vector<ColorStitchDepthBlock> depth_blocks;
    float depth_de = -1.f;   // ΔE2000 predicho de esa receta (solo UI); <0 = sin calcular
    int   depth_rgb = -1;    // 11-nov-2026 — color PREDICHO de esa receta (0xRRGGBB, vista previa); <0 = sin calcular

    template<class Archive> void serialize(Archive& ar) { ar(rgb, profile_id, hidden, band_profiles, zone, depth_blocks, depth_de, depth_rgb); }
    bool operator==(const ColorStitchStickerColor& o) const
        { return rgb == o.rgb && profile_id == o.profile_id && hidden == o.hidden && band_profiles == o.band_profiles
              && zone == o.zone && depth_blocks == o.depth_blocks && depth_de == o.depth_de && depth_rgb == o.depth_rgb; }
    bool operator!=(const ColorStitchStickerColor& o) const { return !(*this == o); }
};

struct ColorStitchSticker
{
    std::string name;                                  // display label (SVG filename stem)
    std::string svg_data;                              // raw SVG text — persisted source of truth
    Transform3d transform{ Transform3d::Identity() };  // sticker-local (mm, z=0) → object frame
    int         profile_id = 0;                        // SurfaceEffectProfile id (0 = unassigned)
    // s348 — multicolour + layer eye (see ColorStitchStickerColor). color_mode records how the
    // recipes were generated at import (0 = flat Solid, 1 = ColorStitch) — UI only, the engine
    // reads the profiles.
    std::vector<ColorStitchStickerColor> colors;
    int         color_mode = 0;
    bool        hidden     = false;                    // whole layer off ⇒ not cut
    // 22-oct-2026 — modo PROFUNDIDAD: cada color usa su `depth_blocks` (capas enteras bajo la cara vista)
    // hasta `depth_max_mm` como mucho (StickerDepth.cpp). `depth_blocks` de aquí = el del sticker de 1 color.
    bool        depth_mode   = false;
    float       depth_max_mm = 5.f;
    std::vector<ColorStitchDepthBlock> depth_blocks;
    // 11-nov-2026 — Select area: triángulos de la cara elegida con el cubo, en el frame del OBJETO
    // (9 floats por triángulo). El slice recorta la silueta a su planta. Vacío = recorte automático.
    // Mover el sticker sobre la cara NO los mueve; cambiar el frame del objeto sí (transform_frame).
    std::vector<float> area_tris;

    bool is_multicolor() const { return !colors.empty(); }
    bool has_area() const { return area_tris.size() >= 9; }

    // Cambio de frame del OBJETO (merge, split, Remesh, origen): mueve la pose y el área juntas.
    void transform_frame(const Transform3d& m)
    {
        transform = m * transform;
        for (size_t i = 0; i + 2 < area_tris.size(); i += 3) {
            const Vec3d p = m * Vec3d(area_tris[i], area_tris[i + 1], area_tris[i + 2]);
            area_tris[i] = float(p.x()); area_tris[i + 1] = float(p.y()); area_tris[i + 2] = float(p.z());
        }
    }

    template<class Archive> void serialize(Archive& ar)
        { ar(name, svg_data, transform, profile_id, colors, color_mode, hidden, depth_mode, depth_max_mm, depth_blocks, area_tris); }
};

inline bool operator==(const ColorStitchSticker& a, const ColorStitchSticker& b)
{
    return a.profile_id == b.profile_id
        && a.transform.matrix() == b.transform.matrix()
        && a.name == b.name
        && a.svg_data == b.svg_data
        && a.colors == b.colors
        && a.color_mode == b.color_mode
        && a.hidden == b.hidden
        && a.depth_mode == b.depth_mode
        && a.depth_max_mm == b.depth_max_mm
        && a.depth_blocks == b.depth_blocks
        && a.area_tris == b.area_tris;
}
inline bool operator!=(const ColorStitchSticker& a, const ColorStitchSticker& b) { return !(a == b); }

// A printable object, possibly having multiple print volumes (each with its own set of parameters and materials),
// and possibly having multiple modifier volumes, each modifier volume with its set of parameters and materials.
// Each ModelObject may be instantiated mutliple times, each instance having different placement on the print bed,
// different rotation and different uniform scaling.
class ModelObject final : public ObjectBase
{
public:
    std::string             name;
    //BBS: add module name for assemble
    std::string             module_name;
    std::string             input_file;    // XXX: consider fs::path
    // Instances of this ModelObject. Each instance defines a shift on the print bed, rotation around the Z axis and a uniform scaling.
    // Instances are owned by this ModelObject.
    ModelInstancePtrs       instances;
    // Printable and modifier volumes, each with its material ID and a set of override parameters.
    // ModelVolumes are owned by this ModelObject.
    ModelVolumePtrs         volumes;
    // Configuration parameters specific to a single ModelObject, overriding the global Slic3r settings.
    ModelConfigObject 		config;
    // Variation of a layer thickness for spans of Z coordinates + optional parameter overrides.
    t_layer_config_ranges   layer_config_ranges;
    // Profile of increasing z to a layer height, to be linearly interpolated when calculating the layers.
    // The pairs of <z, layer_height> are packed into a 1D array.
    LayerHeightProfile      layer_height_profile;
    // Whether or not this object is printable
    bool                    printable { true };

    // This vector holds position of selected support points for SLA. The data are
    // saved in mesh coordinates to allow using them for several instances.
    // The format is (x, y, z, point_size, supports_island)
    sla::SupportPoints      sla_support_points;
    // To keep track of where the points came from (used for synchronization between
    // the SLA gizmo and the backend).
    sla::PointsStatus       sla_points_status = sla::PointsStatus::NoPoints;

    // Holes to be drilled into the object so resin can flow out
    sla::DrainHoles         sla_drain_holes;

    BrimPoints              brim_points;

    /* This vector accumulates the total translation applied to the object by the
        center_around_origin() method. Callers might want to apply the same translation
        to new volumes before adding them to this object in order to preserve alignment
        when user expects that. */
    Vec3d                   origin_translation;

    // BBS: save for compare with new load volumes
    std::vector<ObjectID>   volume_ids;

    // Connectors to be added into the object before cut and are used to create a solid/negative volumes during a cut perform
    CutConnectors cut_connectors;
    CutObjectBase cut_id;

    // NEOTKO_STICKER_TAG — ordered pile of Sandwich Stickers (see struct above).
    // Object-level (a sticker spans volumes), mirrored in assign_copy/serialize,
    // persisted as per-object 3mf metadata (colormix_stickers_b64), compared in
    // Print::apply via model_colorstitch_sticker_data_changed().
    std::vector<ColorStitchSticker> colorstitch_stickers;
    // Derived cache — content hash of the profiles the stickers reference (the
    // stacks live in SurfaceEffectProfileManager, outside the model). Written
    // during apply by model_colorstitch_sticker_data_changed(); not serialized
    // (a stale 0 only costs one extra re-slice, mirroring the painted path).
    uint64_t colorstitch_sticker_profiles_fingerprint = 0;

    // NEOTKO_SVGDECAL_TAG — F3: paint decals of this object (see struct PaintDecal), in the order
    // "Apply all" paints them (later ones on top). Copied in assign_copy, in undo/redo and in the
    // 3mf (neotko_paint_decals_b64). Not part of slicing: what prints is the baked paint.
    std::vector<PaintDecal> paint_decals;
    PaintSymmetry           paint_symmetry;   // F5: where the mirror planes cross (3mf neotko_paint_symmetry)
    // NEOTKO_SURFACE_AREA_TAG (23-nov): saved Surface Areas (Effects); copied, undo/redo, 3mf neotko_paint_areas_b64
    std::vector<PaintSurfaceArea> paint_areas;
    void paint_areas_transform(const Transform3d &m);   // when the object frame changes under them

    // NEOTKO_TEXTUREBUMP_TAG — Fase 4.2 (docs/ATTRIBUTION_TEXTURE_BUMP.md §5 point 4): the base
    // (non-painted-zone) Texture Bump projection plane, orientable beyond the 3 fixed X/Y/Z axes.
    // Restricted at the point of APPLICATION (see TextureBump.cpp's compute_u()) to yaw (rotation
    // around world Z) + XY pivot translation only -- NOT the type, so a future Fase 4b (full 3D
    // tilt) can widen what's allowed here without another storage migration. Identity == the 3
    // legacy fixed axes still work unchanged (see TextureProjectionAxis, kept as a UI preset that
    // sets this transform to a canonical rotation). Read into TextureBumpConfig::plane_transform by
    // PrintObject::make_perimeters(); painted zones carry their OWN copy in
    // TextureBumpZoneProfile::config.plane_transform instead (see TextureBumpZone.hpp), independent
    // of this one. Persisted per-object to 3mf using the SAME pattern as colorstitch_stickers just
    // above (Format/bbs_3mf.cpp, base64 JSON of the 16 matrix doubles) -- NOT CutConnector's
    // Transform3d, which is cereal/undo-redo-only and never reaches the 3mf (verified s181/Fase-4
    // planning; the memory that said otherwise was wrong).
    Transform3d texture_bump_plane_transform{ Transform3d::Identity() };

    // NEOTKO_PRINTORDER_TAG 2_49 — «Print order (Experimental)»: this object's place in every
    // layer (1, 2, 3...), 0 = Free (stock nearest order, after the numbered ones). Lives here and
    // NOT in `config`: a config key would stop identical objects sharing their slice
    // (Print.cpp is_print_object_the_same) and re-slice them. The GUI mirrors it into the plate
    // key neotko_print_order_ranks on every apply. Saved to 3mf (omitted when 0) and undo/redo.
    int neotko_print_rank = 0;

    Model*                  get_model() { return m_model; }
    const Model*            get_model() const { return m_model; }
    // BBS: production extension
    int                     get_backup_id() const;
    template<typename T> const T* get_config_value(const DynamicPrintConfig& global_config, const std::string& config_option) {
        if (config.has(config_option))
            return static_cast<const T*>(config.option(config_option));
        else
            return global_config.option<T>(config_option);
    }

    ModelVolume*            add_volume(const TriangleMesh &mesh, bool modify_to_center_geometry = true);
    ModelVolume*            add_volume(TriangleMesh &&mesh, ModelVolumeType type = ModelVolumeType::MODEL_PART, bool modify_to_center_geometry = true);
    ModelVolume*            add_volume(const ModelVolume &volume, ModelVolumeType type = ModelVolumeType::INVALID);
    ModelVolume*            add_volume(const ModelVolume &volume, TriangleMesh &&mesh);
    ModelVolume*            add_volume_with_shared_mesh(const ModelVolume &other, ModelVolumeType type = ModelVolumeType::MODEL_PART);
    void                    delete_volume(size_t idx);
    void                    clear_volumes();
    void                    sort_volumes(bool full_sort);
    bool                    is_multiparts() const { return volumes.size() > 1; }
    // Checks if any of object volume is painted using the fdm support painting gizmo.
    bool                    is_fdm_support_painted() const;
    // Checks if any of object volume is painted using the seam painting gizmo.
    bool                    is_seam_painted() const;
    // Checks if any of object volume is painted using the multi-material painting gizmo.
    bool                    is_mm_painted() const;
    // Checks if any of object volume is painted using the fuzzy skin painting gizmo.
    bool                    is_fuzzy_skin_painted() const;
    // This object may have a varying layer height by painting or by a table.
    // Even if true is returned, the layer height profile may be "flat" with no difference to default layering.
    bool                    has_custom_layering() const
        { return ! this->layer_config_ranges.empty() || ! this->layer_height_profile.empty(); }

    ModelInstance*          add_instance();
    ModelInstance*          add_instance(const ModelInstance &instance);
    ModelInstance*          add_instance(const Vec3d &offset, const Vec3d &scaling_factor, const Vec3d &rotation, const Vec3d &mirror);
    void                    delete_instance(size_t idx);
    void                    delete_last_instance();
    void                    clear_instances();

    // Returns the bounding box of the transformed instances. This bounding box is approximate and not snug, it is being cached.
    const BoundingBoxf3&    bounding_box_approx() const;
    // Returns an exact bounding box of the transformed instances. The result it is being cached.
    const BoundingBoxf3&    bounding_box_exact() const;
    /**
     * @brief Calculates the bounding box of all instances in assembly-view coordinates.
     * @return The merged assembly-view bounding box.
     */
    BoundingBoxf3           CalculateAssemblyBoundingBox() const;
    // Return minimum / maximum of a printable object transformed into the world coordinate system.
    // All instances share the same min / max Z.
    double                  min_z() const;
    double                  max_z() const;

    void invalidate_bounding_box() {
        m_bounding_box_approx_valid     = false;
        m_bounding_box_exact_valid      = false;
        m_min_max_z_valid               = false;
        m_raw_bounding_box_valid        = false;
        m_raw_mesh_bounding_box_valid   = false;
    }

    // A mesh containing all transformed instances of this object.
    TriangleMesh mesh() const;
    // Non-transformed (non-rotated, non-scaled, non-translated) sum of non-modifier object volumes.
    // Currently used by ModelObject::mesh() and to calculate the 2D envelope for 2D plater.
    TriangleMesh raw_mesh() const;
    // The same as above, but producing a lightweight indexed_triangle_set.
    indexed_triangle_set raw_indexed_triangle_set() const;
    // A transformed snug bounding box around the non-modifier object volumes, without the translation applied.
    // This bounding box is only used for the actual slicing.
    const BoundingBoxf3& raw_bounding_box() const;
    // A snug bounding box around the transformed non-modifier object volumes.
    BoundingBoxf3 instance_bounding_box(size_t instance_idx, bool dont_translate = false) const;
    BoundingBoxf3 instance_bounding_box(const ModelInstance& instance, bool dont_translate = false) const;

	// A snug bounding box of non-transformed (non-rotated, non-scaled, non-translated) sum of non-modifier object volumes.
	const BoundingBoxf3& raw_mesh_bounding_box() const;
	// A snug bounding box of non-transformed (non-rotated, non-scaled, non-translated) sum of all object volumes.
    BoundingBoxf3 full_raw_mesh_bounding_box() const;

    //BBS: add instance convex hull bounding box
    BoundingBoxf3 instance_convex_hull_bounding_box(size_t instance_idx, bool dont_translate = false) const;
    BoundingBoxf3 instance_convex_hull_bounding_box(const ModelInstance* instance, bool dont_translate = false) const;

    // Calculate 2D convex hull of of a projection of the transformed printable volumes into the XY plane.
    // This method is cheap in that it does not make any unnecessary copy of the volume meshes.
    // This method is used by the auto arrange function.
    Polygon       convex_hull_2d(const Transform3d &trafo_instance) const;

    void center_around_origin(bool include_modifiers = true);
    void ensure_on_bed(bool allow_negative_z = false);

    void translate_instances(const Vec3d& vector);
    void translate_instance(size_t instance_idx, const Vec3d& vector);
    void translate(const Vec3d &vector) { this->translate(vector(0), vector(1), vector(2)); }
    void translate(double x, double y, double z);
    void scale(const Vec3d &versor);
    void scale(const double s) { this->scale(Vec3d(s, s, s)); }
    void scale(double x, double y, double z) { this->scale(Vec3d(x, y, z)); }
    /// Scale the current ModelObject to fit by altering the scaling factor of ModelInstances.
    /// It operates on the total size by duplicating the object according to all the instances.
    /// \param size Sizef3 the size vector
    void scale_to_fit(const Vec3d &size);
    void rotate(double angle, Axis axis);
    void rotate(double angle, const Vec3d& axis);
    void mirror(Axis axis);

    // This method could only be called before the meshes of this ModelVolumes are not shared!
    void scale_mesh_after_creation(const float scale);
    void convert_units(ModelObjectPtrs&new_objects, ConversionType conv_type, std::vector<int> volume_idxs);

    size_t materials_count() const;
    size_t facets_count() const;
    size_t parts_count() const;
    // invalidate cut state for this object and its connectors/volumes
    void invalidate_cut();
    // delete volumes which are marked as connector for this object
    void delete_connectors();
    void clone_for_cut(ModelObject **obj);

    void split(ModelObjectPtrs*new_objects);
    void merge();

    // BBS: Boolean opts - Musang King
    bool make_boolean(ModelObject *cut_object, const std::string &boolean_opts);

    ModelObjectPtrs merge_volumes(std::vector<int>& vol_indeces);//BBS
    // Support for non-uniform scaling of instances. If an instance is rotated by angles, which are not multiples of ninety degrees,
    // then the scaling in world coordinate system is not representable by the Geometry::Transformation structure.
    // This situation is solved by baking in the instance transformation into the mesh vertices.
    // Rotation and mirroring is being baked in. In case the instance scaling was non-uniform, it is baked in as well.
    void bake_xy_rotation_into_meshes(size_t instance_idx);

    double get_instance_min_z(size_t instance_idx) const;
    double get_instance_max_z(size_t instance_idx) const;

    // Print object statistics to console.
    void print_info() const;

    std::string get_export_filename() const;

    // Get full stl statistics for all object's meshes
    TriangleMeshStats get_object_stl_stats() const;
    // Get count of errors in the mesh( or all object's meshes, if volume index isn't defined)
    int         get_repaired_errors_count(const int vol_idx = -1) const;

    // Detect if object has at least one solid mash
    bool has_solid_mesh() const;
    bool is_cut() const { return cut_id.id().valid(); }
    bool has_connectors() const;
private:
    friend class Model;
    // This constructor assigns new ID to this ModelObject and its config.
    explicit ModelObject(Model* model) : m_model(model), origin_translation(Vec3d::Zero())
    {
        assert(this->id().valid());
        assert(this->config.id().valid());
        assert(this->layer_height_profile.id().valid());
    }
    explicit ModelObject(int) : ObjectBase(-1), config(-1), layer_height_profile(-1), origin_translation(Vec3d::Zero())
    {
        assert(this->id().invalid());
        assert(this->config.id().invalid());
        assert(this->layer_height_profile.id().invalid());
    }
	~ModelObject();
	void assign_new_unique_ids_recursive() override;

    // To be able to return an object from own copy / clone methods. Hopefully the compiler will do the "Copy elision"
    // (Omits copy and move(since C++11) constructors, resulting in zero - copy pass - by - value semantics).
    ModelObject(const ModelObject &rhs) : ObjectBase(-1), config(-1), layer_height_profile(-1), m_model(rhs.m_model) {
    	assert(this->id().invalid());
        assert(this->config.id().invalid());
        assert(this->layer_height_profile.id().invalid());
        assert(rhs.id() != rhs.config.id());
        assert(rhs.id() != rhs.layer_height_profile.id());
    	this->assign_copy(rhs);
    	assert(this->id().valid());
        assert(this->config.id().valid());
        assert(this->layer_height_profile.id().valid());
        assert(this->id() != this->config.id());
        assert(this->id() != this->layer_height_profile.id());
    	assert(this->id() == rhs.id());
        assert(this->config.id() == rhs.config.id());
        assert(this->layer_height_profile.id() == rhs.layer_height_profile.id());
    }
    explicit ModelObject(ModelObject &&rhs) : ObjectBase(-1), config(-1), layer_height_profile(-1) {
    	assert(this->id().invalid());
        assert(this->config.id().invalid());
        assert(this->layer_height_profile.id().invalid());
        assert(rhs.id() != rhs.config.id());
        assert(rhs.id() != rhs.layer_height_profile.id());
    	this->assign_copy(std::move(rhs));
    	assert(this->id().valid());
        assert(this->config.id().valid());
        assert(this->layer_height_profile.id().valid());
        assert(this->id() != this->config.id());
        assert(this->id() != this->layer_height_profile.id());
    	assert(this->id() == rhs.id());
        assert(this->config.id() == rhs.config.id());
        assert(this->layer_height_profile.id() == rhs.layer_height_profile.id());
    }
    ModelObject& operator=(const ModelObject &rhs) {
    	this->assign_copy(rhs);
    	m_model = rhs.m_model;
    	assert(this->id().valid());
        assert(this->config.id().valid());
        assert(this->layer_height_profile.id().valid());
        assert(this->id() != this->config.id());
        assert(this->id() != this->layer_height_profile.id());
    	assert(this->id() == rhs.id());
        assert(this->config.id() == rhs.config.id());
        assert(this->layer_height_profile.id() == rhs.layer_height_profile.id());
    	return *this;
    }
    ModelObject& operator=(ModelObject &&rhs) {
    	this->assign_copy(std::move(rhs));
    	m_model = rhs.m_model;
    	assert(this->id().valid());
        assert(this->config.id().valid());
        assert(this->layer_height_profile.id().valid());
        assert(this->id() != this->config.id());
        assert(this->id() != this->layer_height_profile.id());
    	assert(this->id() == rhs.id());
        assert(this->config.id() == rhs.config.id());
        assert(this->layer_height_profile.id() == rhs.layer_height_profile.id());
    	return *this;
    }
	void set_new_unique_id() {
        ObjectBase::set_new_unique_id();
        this->config.set_new_unique_id();
        this->layer_height_profile.set_new_unique_id();
    }

    OBJECTBASE_DERIVED_COPY_MOVE_CLONE(ModelObject)

    // Parent object, owning this ModelObject. Set to nullptr here, so the macros above will have it initialized.
    Model                *m_model { nullptr };

    // Bounding box, cached.
    mutable BoundingBoxf3 m_bounding_box_approx;
    mutable bool          m_bounding_box_approx_valid { false };
    mutable BoundingBoxf3 m_bounding_box_exact;
    mutable bool          m_bounding_box_exact_valid { false };
    mutable bool          m_min_max_z_valid { false };
    mutable BoundingBoxf3 m_raw_bounding_box;
    mutable bool          m_raw_bounding_box_valid { false };
    mutable BoundingBoxf3 m_raw_mesh_bounding_box;
    mutable bool          m_raw_mesh_bounding_box_valid { false };

    // Only use this method if now the source and dest ModelObjects are equal, for example they were synchronized by Print::apply().
    void copy_transformation_caches(const ModelObject &src) {
        m_bounding_box_approx             = src.m_bounding_box_approx;
        m_bounding_box_approx_valid       = src.m_bounding_box_approx_valid;
        m_bounding_box_exact              = src.m_bounding_box_exact;
        m_bounding_box_exact_valid        = src.m_bounding_box_exact_valid;
        m_min_max_z_valid                 = src.m_min_max_z_valid;
        m_raw_bounding_box                = src.m_raw_bounding_box;
        m_raw_bounding_box_valid          = src.m_raw_bounding_box_valid;
        m_raw_mesh_bounding_box           = src.m_raw_mesh_bounding_box;
        m_raw_mesh_bounding_box_valid     = src.m_raw_mesh_bounding_box_valid;
    }

    // Called by Print::apply() to set the model pointer after making a copy.
    friend class Print;
    friend class SLAPrint;
    void        set_model(Model *model) { m_model = model; }

    // Undo / Redo through the cereal serialization library
	friend class cereal::access;
	friend class UndoRedo::StackImpl;
	// Used for deserialization -> Don't allocate any IDs for the ModelObject or its config.
	ModelObject() :
        ObjectBase(-1), config(-1), layer_height_profile(-1) {
		assert(this->id().invalid());
        assert(this->config.id().invalid());
        assert(this->layer_height_profile.id().invalid());
	}
    template<class Archive> void save(Archive& ar) const {
        ar(cereal::base_class<ObjectBase>(this));
        Internal::StaticSerializationWrapper<ModelConfigObject const> config_wrapper(config);
        Internal::StaticSerializationWrapper<LayerHeightProfile const> layer_heigth_profile_wrapper(layer_height_profile);
        ar(name, module_name, input_file, instances, volumes, config_wrapper, layer_config_ranges, layer_heigth_profile_wrapper,
            sla_support_points, sla_points_status, sla_drain_holes, printable, origin_translation, brim_points,
            m_bounding_box_approx, m_bounding_box_approx_valid,
            m_bounding_box_exact, m_bounding_box_exact_valid, m_min_max_z_valid,
            m_raw_bounding_box, m_raw_bounding_box_valid, m_raw_mesh_bounding_box, m_raw_mesh_bounding_box_valid,
            cut_connectors, cut_id, colorstitch_stickers, // NEOTKO_STICKER_TAG — undo/redo covers the sticker pile
            paint_decals, paint_symmetry, // NEOTKO_SVGDECAL_TAG — F3/F5, undo/redo
            paint_areas, // NEOTKO_SURFACE_AREA_TAG (23-nov), undo/redo
            texture_bump_plane_transform, // NEOTKO_TEXTUREBUMP_TAG — Fase 4.2, undo/redo
            neotko_print_rank); // NEOTKO_PRINTORDER_TAG 2_49, undo/redo
    }
    template<class Archive> void load(Archive& ar) {
        ar(cereal::base_class<ObjectBase>(this));
        Internal::StaticSerializationWrapper<ModelConfigObject> config_wrapper(config);
        Internal::StaticSerializationWrapper<LayerHeightProfile> layer_heigth_profile_wrapper(layer_height_profile);
        // BBS: add backup, check modify
        SaveObjectGaurd gaurd(*this);
        ar(name, module_name, input_file, instances, volumes, config_wrapper, layer_config_ranges, layer_heigth_profile_wrapper,
            sla_support_points, sla_points_status, sla_drain_holes, printable, origin_translation, brim_points,
            m_bounding_box_approx, m_bounding_box_approx_valid,
            m_bounding_box_exact, m_bounding_box_exact_valid, m_min_max_z_valid,
            m_raw_bounding_box, m_raw_bounding_box_valid, m_raw_mesh_bounding_box, m_raw_mesh_bounding_box_valid,
            cut_connectors, cut_id, colorstitch_stickers, // NEOTKO_STICKER_TAG — undo/redo covers the sticker pile
            paint_decals, paint_symmetry, // NEOTKO_SVGDECAL_TAG — F3/F5, undo/redo
            paint_areas, // NEOTKO_SURFACE_AREA_TAG (23-nov), undo/redo
            texture_bump_plane_transform, // NEOTKO_TEXTUREBUMP_TAG — Fase 4.2, undo/redo
            neotko_print_rank); // NEOTKO_PRINTORDER_TAG 2_49, undo/redo
        std::vector<ObjectID> volume_ids2;
        std::transform(volumes.begin(), volumes.end(), std::back_inserter(volume_ids2), std::mem_fn(&ObjectBase::id));
        if (volume_ids != volume_ids2)
            Slic3r::save_object_mesh(*this);
        volume_ids.clear();
    }

    // Called by Print::validate() from the UI thread.
    unsigned int update_instances_print_volume_state(const BuildVolume &build_volume);

    // Called by min_z(), max_z()
    void update_min_max_z();
};

enum class ConversionType : int {
    CONV_TO_INCH,
    CONV_FROM_INCH,
    CONV_TO_METER,
    CONV_FROM_METER,
};

enum class En3mfType : int {
    From_BBS,
    From_Prusa,
    From_Other
};

class FacetsAnnotation final : public ObjectWithTimestamp {
public:
    // Assign the content if the timestamp differs, don't assign an ObjectID.
    void assign(const FacetsAnnotation &rhs) { if (! this->timestamp_matches(rhs)) { m_data = rhs.m_data; this->copy_timestamp(rhs); } }
    void assign(FacetsAnnotation &&rhs) { if (! this->timestamp_matches(rhs)) { m_data = std::move(rhs.m_data); this->copy_timestamp(rhs); } }
    const TriangleSelector::TriangleSplittingData &get_data() const noexcept { return m_data; }
    bool set(const TriangleSelector& selector);
    indexed_triangle_set get_facets(const ModelVolume& mv, EnforcerBlockerType type) const;
    // BBS
    void get_facets(const ModelVolume& mv, std::vector<indexed_triangle_set>& facets_per_type) const;
    void                 set_enforcer_block_type_limit(const ModelVolume&  mv,
                                                       EnforcerBlockerType max_type,
                                                       EnforcerBlockerType to_delete_filament = EnforcerBlockerType::NONE,
                                                       EnforcerBlockerType replace_filament   = EnforcerBlockerType::NONE);
    void                 remap_enforcer_block_types(const ModelVolume& mv,
                                                    EnforcerBlockerType max_type,
                                                    const EnforcerBlockerStateMap &state_map);
    indexed_triangle_set get_facets_strict(const ModelVolume& mv, EnforcerBlockerType type) const;
    bool has_facets(const ModelVolume& mv, EnforcerBlockerType type) const;
    bool empty() const { return m_data.triangles_to_split.empty(); }

    // Following method clears the config and increases its timestamp, so the deleted
    // state is considered changed from perspective of the undo/redo stack.
    void reset();

    // Serialize triangle into string, for serialization into 3MF/AMF.
    std::string get_triangle_as_string(int i) const;

    // Before deserialization, reserve space for n_triangles.
    void reserve(int n_triangles) { m_data.triangles_to_split.reserve(n_triangles); }
    // Deserialize triangles one by one, with strictly increasing triangle_id.
    void set_triangle_from_string(int triangle_id, const std::string& str);
    // After deserializing the last triangle, shrink data to fit.
    void shrink_to_fit() { m_data.triangles_to_split.shrink_to_fit(); m_data.bitstream.shrink_to_fit(); }
    bool equals(const FacetsAnnotation &other) const;

private:
    // Constructors to be only called by derived classes.
    // Default constructor to assign a unique ID.
    explicit FacetsAnnotation() = default;
    // Constructor with ignored int parameter to assign an invalid ID, to be replaced
    // by an existing ID copied from elsewhere.
    explicit FacetsAnnotation(int) : ObjectWithTimestamp(-1) {}
    // Copy constructor copies the ID.
    explicit FacetsAnnotation(const FacetsAnnotation &rhs) = default;
    // Move constructor copies the ID.
    explicit FacetsAnnotation(FacetsAnnotation &&rhs) = default;

    // called by ModelVolume::assign_copy()
    FacetsAnnotation& operator=(const FacetsAnnotation &rhs) = default;
    FacetsAnnotation& operator=(FacetsAnnotation &&rhs) = default;

    friend class cereal::access;
    friend class UndoRedo::StackImpl;

    template<class Archive> void serialize(Archive &ar)
    {
        ar(cereal::base_class<ObjectWithTimestamp>(this), m_data);
    }

    TriangleSelector::TriangleSplittingData m_data;

    // To access set_new_unique_id() when copy / pasting a ModelVolume.
    friend class ModelVolume;
};

// An object STL, or a modifier volume, over which a different set of parameters shall be applied.
// ModelVolume instances are owned by a ModelObject.
class ModelVolume final : public ObjectBase
{
public:
    std::string         name;
    // struct used by reload from disk command to recover data from disk
    struct Source
    {
        std::string input_file;
        int object_idx{ -1 };
        int volume_idx{ -1 };
        Vec3d mesh_offset{ Vec3d::Zero() };
        Geometry::Transformation transform;
        bool is_converted_from_inches{ false };
        bool is_converted_from_meters{ false };
        bool is_from_builtin_objects{ false };

        template<class Archive> void serialize(Archive& ar) { 
            //FIXME Vojtech: Serialize / deserialize only if the Source is set.
            // likely testing input_file or object_idx would be sufficient.
            ar(input_file, object_idx, volume_idx, mesh_offset, transform, is_converted_from_inches, is_converted_from_meters, is_from_builtin_objects);
        }
    };
    Source              source;

    // struct used by cut command 
    // It contains information about connetors
    struct CutInfo
    {
        bool                is_from_upper{ true };
        bool                is_connector{ false };
        bool                is_processed{ true };
        CutConnectorType    connector_type{ CutConnectorType::Plug };
        float               radius_tolerance{ 0.f };// [0.f : 1.f]
        float               height_tolerance{ 0.f };// [0.f : 1.f]

        CutInfo() = default;
        CutInfo(CutConnectorType type, float rad_tolerance, float h_tolerance, bool processed = false) :
        is_connector(true),
        is_processed(processed),
        connector_type(type),
        radius_tolerance(rad_tolerance),
        height_tolerance(h_tolerance)
        {}

        void set_processed() { is_processed = true; }
        void invalidate()    { is_connector = false; }
        void reset_from_upper() { is_from_upper = true; }

        template<class Archive> inline void serialize(Archive& ar) {
            ar(is_connector, is_processed, connector_type, radius_tolerance, height_tolerance);
        }
    };
    CutInfo             cut_info;

    bool                is_from_upper() const    { return cut_info.is_from_upper; }
    void                reset_from_upper()       { cut_info.reset_from_upper(); }

    bool                is_cut_connector() const { return cut_info.is_processed && cut_info.is_connector; }
    void                invalidate_cut_info()    { cut_info.invalidate(); }

    // The triangular model.
    const TriangleMesh& mesh() const { return *m_mesh.get(); }
    std::shared_ptr<const TriangleMesh> mesh_ptr() const { return m_mesh; }
    void                set_mesh(const TriangleMesh &mesh) { m_mesh = std::make_shared<const TriangleMesh>(mesh); }
    void                set_mesh(TriangleMesh &&mesh) { m_mesh = std::make_shared<const TriangleMesh>(std::move(mesh)); }
    void                set_mesh(const indexed_triangle_set &mesh) { m_mesh = std::make_shared<const TriangleMesh>(mesh); }
    void                set_mesh(indexed_triangle_set &&mesh) { m_mesh = std::make_shared<const TriangleMesh>(std::move(mesh)); }
    void                set_mesh(std::shared_ptr<const TriangleMesh> &mesh) { m_mesh = mesh; }
    void                set_mesh(std::unique_ptr<const TriangleMesh> &&mesh) { m_mesh = std::move(mesh); }
	void				reset_mesh() { m_mesh = std::make_shared<const TriangleMesh>(); }
    const std::shared_ptr<const TriangleMesh>& get_mesh_shared_ptr() const { return m_mesh; }
    // Configuration parameters specific to an object model geometry or a modifier volume, 
    // overriding the global Slic3r settings and the ModelObject settings.
    ModelConfigObject	config;

    // List of mesh facets to be supported/unsupported.
    FacetsAnnotation    supported_facets;

    // List of seam enforcers/blockers.
    FacetsAnnotation    seam_facets;

    // List of mesh facets painted for MMU segmentation.
    FacetsAnnotation    mmu_segmentation_facets;

    // List of mesh facets painted for fuzzy skin.
    FacetsAnnotation    fuzzy_skin_facets;

    // NEOTKO_PROFILE_TAG_START — ColorStitch Painter per-triangle paint data.
    // Per-triangle slot stored via TriangleSelector (2-bit prefix + 4-bit extension
    // nibbles, same scheme MMU uses for >16 extruders), so state values well beyond
    // 15 round-trip. NEOTKO_COLORSTITCH_TAG — s137: 255 (= EnforcerBlockerType::
    // ExtruderMax sentinel) → 254 usable slots (index 0 unused = unpainted). The 3mf
    // slot table is CSV-iterated, so old projects (≤30 entries) load forward-compatibly.
    static constexpr int COLORSTITCH_SLOT_COUNT = 255;  // index 0 unused + slots 1..254
    FacetsAnnotation    colorstitch_paint_facets;
    // Slot → SurfaceEffectProfile id mapping. Index 0 unused (slot 0 = unpainted).
    int                 colorstitch_slot_to_profile_id[COLORSTITCH_SLOT_COUNT] = {0};
    // NEOTKO_COLORSTITCH_TAG — content fingerprint of the referenced profiles. Profile
    // content lives in SurfaceEffectProfileManager (outside the model), so editing a tool
    // doesn't change facets/slot-map → Print::apply would consider the volume identical
    // and skip re-slice. The painter recomputes this; Print::apply compares it → editing
    // a colour triggers re-slice. 0 = no painted profiles / not yet computed.
    uint64_t            colorstitch_profiles_fingerprint = 0;
    // NEOTKO_PROFILE_TAG_END

    // NEOTKO_TEXTUREBUMP_TAG_START — Fase 3 (paint a zone, give it its own Texture Bump). Own
    // canvas, deliberately independent from colorstitch_paint_facets above (painting a texture zone
    // and painting a colour zone are different physical questions and need not share boundaries).
    // Same 255-slot encoding (index 0 = unpainted, 1..254 = zones) for the same reason ColorStitch
    // uses it: FacetsAnnotation's 2-bit prefix + 4-bit extension nibble scheme already round-trips
    // states well beyond 15.
    FacetsAnnotation    texture_bump_paint_facets;
    // Slot → TextureBumpZoneManager zone id mapping (TextureBumpZone.hpp). Index 0 unused.
    int                 texture_bump_slot_to_zone_id[COLORSTITCH_SLOT_COUNT] = {0};
    // Content fingerprint of the referenced zones (TextureBumpZoneManager::fingerprint_of_ids),
    // same role as colorstitch_profiles_fingerprint above: zone content (image/scale/thickness) lives
    // outside the model, so editing it without repainting wouldn't otherwise change facets/slot
    // map and Print::apply would skip re-slicing.
    uint64_t            texture_bump_zones_fingerprint = 0;
    // NEOTKO_TEXTUREBUMP_TAG_END

    // NEOTKO_PRINTORDER_TAG 2_49 — «Print order», inside an object: this part's place among the
    // parts of its object (shown as 2.1, 2.2...), 0 = Free (Orca's order, after the numbered ones).
    // Same scheme as ModelObject::neotko_print_rank: not in `config` (would re-slice), mirrored by
    // the GUI into neotko_print_order_part_ranks, 3mf (omitted when 0) and undo/redo.
    int                 neotko_print_rank = 0;

    // NEOTKO_PRIMGEN_TAG 5-nov-2026 — Primitive Generator recipe ("ring;d=18;w=3;h=6"), empty for any
    // other mesh. Lets the generator reopen the shape with its numbers. 3mf + undo/redo + copies.
    std::string         neotko_primitive_recipe;
    // NEOTKO_PRIMGEN_TAG — for an OpenSCAD shape, the script itself (plain text), so a 3mf carries
    // its own "factory". Empty for built-in shapes. 3mf (base64) + undo/redo + copies.
    std::string         neotko_primitive_script;

    // BBS: quick access for volume extruders, 1 based
    mutable std::vector<int> mmuseg_extruders;
    mutable Timestamp        mmuseg_ts;

    // List of exterior faces
    FacetsAnnotation    exterior_facets;

    // Is set only when volume is Embossed Text type
    // Contain information how to re-create volume
    std::optional<TextConfiguration> text_configuration;

    // Is set only when volume is Embossed Shape
    // Contain 2d information about embossed shape to be editabled
    std::optional<EmbossShape> emboss_shape; 

    // A parent object owning this modifier volume.
    ModelObject*        get_object() const { return this->object; }
    ModelVolumeType     type() const { return m_type; }
    void                set_type(const ModelVolumeType t) { m_type = t; }
	bool                is_model_part()         const { return m_type == ModelVolumeType::MODEL_PART; }
    bool                is_negative_volume()    const { return m_type == ModelVolumeType::NEGATIVE_VOLUME; }
	bool                is_modifier()           const { return m_type == ModelVolumeType::PARAMETER_MODIFIER; }
	bool                is_support_enforcer()   const { return m_type == ModelVolumeType::SUPPORT_ENFORCER; }
	bool                is_support_blocker()    const { return m_type == ModelVolumeType::SUPPORT_BLOCKER; }
	bool                is_support_modifier()   const { return m_type == ModelVolumeType::SUPPORT_BLOCKER || m_type == ModelVolumeType::SUPPORT_ENFORCER; }
    bool                is_text()               const { return text_configuration.has_value(); }
    bool                is_svg() const { return emboss_shape.has_value()  && !text_configuration.has_value(); }
    bool                is_the_only_one_part() const; // behave like an object
    t_model_material_id material_id() const { return m_material_id; }
    void                set_material_id(t_model_material_id material_id);
    void                reset_extra_facets();
    ModelMaterial*      material() const;
    void                set_material(t_model_material_id material_id, const ModelMaterial &material);
    // Extract the current extruder ID based on this ModelVolume's config and the parent ModelObject's config.
    // Extruder ID is only valid for FFF. Returns -1 for SLA or if the extruder ID is not applicable (support volumes).
    int                 extruder_id() const;

    bool                is_splittable() const;

    // BBS
    std::vector<int>    get_extruders() const;
    void                update_extruder_count(size_t extruder_count);
    void                update_extruder_count_when_delete_filament(size_t extruder_count, size_t filament_id, int replace_filament_id = -1);
    void                remap_extruder_ids(size_t extruder_count, const EnforcerBlockerStateMap &state_map);

    // Split this volume, append the result to the object owning this volume.
    // Return the number of volumes created from this one.
    // This is useful to assign different materials to different volumes of an object.
    size_t              split(unsigned int max_extruders);
    void                translate(double x, double y, double z) { translate(Vec3d(x, y, z)); }
    void                translate(const Vec3d& displacement);
    void                scale(const Vec3d& scaling_factors);
    void                scale(double x, double y, double z) { scale(Vec3d(x, y, z)); }
    void                scale(double s) { scale(Vec3d(s, s, s)); }
    void                rotate(double angle, Axis axis);
    void                rotate(double angle, const Vec3d& axis);
    void                mirror(Axis axis);

    // This method could only be called before the meshes of this ModelVolumes are not shared!
    void                scale_geometry_after_creation(const Vec3f &versor);
    void                scale_geometry_after_creation(const float scale) { this->scale_geometry_after_creation(Vec3f(scale, scale, scale)); }

    // Translates the mesh and the convex hull so that the origin of their vertices is in the center of this volume's bounding box.
    // Attention! This method may only be called just after ModelVolume creation! It must not be called once the TriangleMesh of this ModelVolume is shared!
    void                center_geometry_after_creation(bool update_source_offset = true);

    void                calculate_convex_hull();
    const TriangleMesh& get_convex_hull() const;
    const std::shared_ptr<const TriangleMesh>& get_convex_hull_shared_ptr() const { return m_convex_hull; }
    //BBS: add convex_hell_2d related logic
    const Polygon& get_convex_hull_2d(const Transform3d &trafo_instance) const;
    void invalidate_convex_hull_2d()
    {
        m_convex_hull_2d.clear();
    }

    // Get count of errors in the mesh
    int                 get_repaired_errors_count() const;

    // Helpers for loading / storing into AMF / 3MF files.
    static ModelVolumeType type_from_string(const std::string &s);
    static std::string  type_to_string(const ModelVolumeType t);

    const Geometry::Transformation& get_transformation() const { return m_transformation; }
    void set_transformation(const Geometry::Transformation& transformation) { m_transformation = transformation; }
    void set_transformation(const Transform3d& trafo) { m_transformation.set_matrix(trafo); }

    Vec3d get_offset() const { return m_transformation.get_offset(); }

    double get_offset(Axis axis) const { return m_transformation.get_offset(axis); }

    void set_offset(const Vec3d& offset) { m_transformation.set_offset(offset); }
    void set_offset(Axis axis, double offset) { m_transformation.set_offset(axis, offset); }

    Vec3d get_rotation() const { return m_transformation.get_rotation(); }
    double get_rotation(Axis axis) const { return m_transformation.get_rotation(axis); }

    void set_rotation(const Vec3d& rotation) { m_transformation.set_rotation(rotation); }
    void set_rotation(Axis axis, double rotation) { m_transformation.set_rotation(axis, rotation); }

    Vec3d get_scaling_factor() const { return m_transformation.get_scaling_factor(); }
    double get_scaling_factor(Axis axis) const { return m_transformation.get_scaling_factor(axis); }

    void set_scaling_factor(const Vec3d& scaling_factor) { m_transformation.set_scaling_factor(scaling_factor); }
    void set_scaling_factor(Axis axis, double scaling_factor) { m_transformation.set_scaling_factor(axis, scaling_factor); }

    Vec3d get_mirror() const { return m_transformation.get_mirror(); }
    double get_mirror(Axis axis) const { return m_transformation.get_mirror(axis); }
    bool is_left_handed() const { return m_transformation.is_left_handed(); }

    void set_mirror(const Vec3d& mirror) { m_transformation.set_mirror(mirror); }
    void set_mirror(Axis axis, double mirror) { m_transformation.set_mirror(axis, mirror); }
    void convert_from_imperial_units();
    void convert_from_meters();

    const Transform3d& get_matrix() const { return m_transformation.get_matrix(); }
    Transform3d get_matrix_no_offset() const { return m_transformation.get_matrix_no_offset(); }

	void set_new_unique_id() {
        ObjectBase::set_new_unique_id();
        this->config.set_new_unique_id();
        this->supported_facets.set_new_unique_id();
        this->seam_facets.set_new_unique_id();
        this->mmu_segmentation_facets.set_new_unique_id();
        this->fuzzy_skin_facets.set_new_unique_id();
        this->colorstitch_paint_facets.set_new_unique_id(); // NEOTKO_PROFILE_TAG — duplicate gets its own paint id
        this->texture_bump_paint_facets.set_new_unique_id(); // NEOTKO_TEXTUREBUMP_TAG — same reason
    }

    bool is_fdm_support_painted() const { return !this->supported_facets.empty(); }
    bool is_seam_painted() const { return !this->seam_facets.empty(); }
    bool is_mm_painted() const { return !this->mmu_segmentation_facets.empty(); }
    bool is_fuzzy_skin_painted() const { return !this->fuzzy_skin_facets.empty(); }
    
    // Orca: Implement prusa's filament shrink compensation approach
    // Returns 0-based indices of extruders painted by multi-material painting gizmo.
     std::vector<size_t> get_extruders_from_multi_material_painting() const;

protected:
	friend class Print;
    friend class SLAPrint;
    friend class Model;
	friend class ModelObject;
    friend void model_volume_list_update_supports(ModelObject& model_object_dst, const ModelObject& model_object_new);

	// Copies IDs of both the ModelVolume and its config.
	explicit ModelVolume(const ModelVolume &rhs) = default;
    void     set_model_object(ModelObject *model_object) { object = model_object; }
	void 	 assign_new_unique_ids_recursive() override;
    void     transform_this_mesh(const Transform3d& t, bool fix_left_handed);
    void     transform_this_mesh(const Matrix3d& m, bool fix_left_handed);

private:
    // Parent object owning this ModelVolume.
    ModelObject*                    	object;
    // The triangular model.
    std::shared_ptr<const TriangleMesh> m_mesh;
    // Is it an object to be printed, or a modifier volume?
    ModelVolumeType                 	m_type;
    t_model_material_id             	m_material_id;
    mutable bool m_mmuseg_extruders_has_0_extruder{ true };
    // The convex hull of this model's mesh.
    std::shared_ptr<const TriangleMesh> m_convex_hull;
    //BBS: add convex hull 2d related logic
    mutable Polygon                     m_convex_hull_2d; //BBS, used for convex_hell_2d acceleration
    mutable Transform3d                 m_cached_trans_matrix; //BBS, used for convex_hell_2d acceleration
    mutable Polygon                     m_cached_2d_polygon;   //BBS, used for convex_hell_2d acceleration
    Geometry::Transformation        	m_transformation;

    //BBS: add convex_hell_2d related logic
    void  calculate_convex_hull_2d(const Geometry::Transformation &transformation) const;

    // flag to optimize the checking if the volume is splittable
    //     -1   ->   is unknown value (before first cheking)
    //      0   ->   is not splittable
    //      1   ->   is splittable
    mutable int               		m_is_splittable{ -1 };

	ModelVolume(ModelObject *object, const TriangleMesh &mesh, ModelVolumeType type = ModelVolumeType::MODEL_PART) : m_mesh(new TriangleMesh(mesh)), m_type(type), object(object)
    {
		assert(this->id().valid());
        assert(this->config.id().valid());
        assert(this->supported_facets.id().valid());
        assert(this->seam_facets.id().valid());
        assert(this->mmu_segmentation_facets.id().valid());
        assert(this->fuzzy_skin_facets.id().valid());
        assert(this->id() != this->config.id());
        assert(this->id() != this->supported_facets.id());
        assert(this->id() != this->seam_facets.id());
        assert(this->id() != this->mmu_segmentation_facets.id());
        assert(this->id() != this->fuzzy_skin_facets.id());
        if (mesh.facets_count() > 1)
            calculate_convex_hull();
    }
    ModelVolume(ModelObject *object, const std::shared_ptr<const TriangleMesh> &mesh, ModelVolumeType type = ModelVolumeType::MODEL_PART) : m_mesh(mesh), m_type(type), object(object)
    {
		assert(this->id().valid());
        assert(this->config.id().valid());
        assert(this->supported_facets.id().valid());
        assert(this->seam_facets.id().valid());
        assert(this->mmu_segmentation_facets.id().valid());
        assert(this->fuzzy_skin_facets.id().valid());
        assert(this->id() != this->config.id());
        assert(this->id() != this->supported_facets.id());
        assert(this->id() != this->seam_facets.id());
        assert(this->id() != this->mmu_segmentation_facets.id());
        assert(this->id() != this->fuzzy_skin_facets.id());
    }
    ModelVolume(ModelObject *object, TriangleMesh &&mesh, TriangleMesh &&convex_hull, ModelVolumeType type = ModelVolumeType::MODEL_PART) :
		m_mesh(new TriangleMesh(std::move(mesh))), m_convex_hull(new TriangleMesh(std::move(convex_hull))), m_type(type), object(object) {
		assert(this->id().valid());
        assert(this->config.id().valid());
        assert(this->supported_facets.id().valid());
        assert(this->seam_facets.id().valid());
        assert(this->mmu_segmentation_facets.id().valid());
        assert(this->fuzzy_skin_facets.id().valid());
        assert(this->id() != this->config.id());
        assert(this->id() != this->supported_facets.id());
        assert(this->id() != this->seam_facets.id());
        assert(this->id() != this->mmu_segmentation_facets.id());
        assert(this->id() != this->fuzzy_skin_facets.id());
	}

    // Copying an existing volume, therefore this volume will get a copy of the ID assigned.
    ModelVolume(ModelObject *object, const ModelVolume &other) :
        ObjectBase(other),
        name(other.name), source(other.source), m_mesh(other.m_mesh), m_convex_hull(other.m_convex_hull),
        config(other.config), m_type(other.m_type), object(object), m_transformation(other.m_transformation),
        supported_facets(other.supported_facets), seam_facets(other.seam_facets), mmu_segmentation_facets(other.mmu_segmentation_facets),
        fuzzy_skin_facets(other.fuzzy_skin_facets), colorstitch_paint_facets(other.colorstitch_paint_facets),
        texture_bump_paint_facets(other.texture_bump_paint_facets), cut_info(other.cut_info), text_configuration(other.text_configuration), emboss_shape(other.emboss_shape)
    {
		assert(this->id().valid()); 
        assert(this->config.id().valid()); 
        assert(this->supported_facets.id().valid());
        assert(this->seam_facets.id().valid());
        assert(this->mmu_segmentation_facets.id().valid());
        assert(this->fuzzy_skin_facets.id().valid());
        assert(this->id() != this->config.id());
        assert(this->id() != this->supported_facets.id());
        assert(this->id() != this->seam_facets.id());
        assert(this->id() != this->mmu_segmentation_facets.id());
		assert(this->id() == other.id());
        assert(this->config.id() == other.config.id());
        assert(this->supported_facets.id() == other.supported_facets.id());
        assert(this->seam_facets.id() == other.seam_facets.id());
        assert(this->mmu_segmentation_facets.id() == other.mmu_segmentation_facets.id());
        assert(this->fuzzy_skin_facets.id() == other.fuzzy_skin_facets.id());
        // NEOTKO_PROFILE_TAG — slot→profile table + content fingerprint are plain values, copy them.
        for (int _s = 0; _s < COLORSTITCH_SLOT_COUNT; ++_s)
            this->colorstitch_slot_to_profile_id[_s] = other.colorstitch_slot_to_profile_id[_s];
        this->colorstitch_profiles_fingerprint = other.colorstitch_profiles_fingerprint;
        // NEOTKO_TEXTUREBUMP_TAG — same treatment for the Texture Bump zone slot table.
        for (int _s = 0; _s < COLORSTITCH_SLOT_COUNT; ++_s)
            this->texture_bump_slot_to_zone_id[_s] = other.texture_bump_slot_to_zone_id[_s];
        this->texture_bump_zones_fingerprint = other.texture_bump_zones_fingerprint;
        this->neotko_print_rank = other.neotko_print_rank; // NEOTKO_PRINTORDER_TAG 2_49
        this->neotko_primitive_recipe = other.neotko_primitive_recipe; // NEOTKO_PRIMGEN_TAG
        this->neotko_primitive_script = other.neotko_primitive_script; // NEOTKO_PRIMGEN_TAG
        this->set_material_id(other.material_id());
    }
    // Providing a new mesh, therefore this volume will get a new unique ID assigned.
    ModelVolume(ModelObject *object, const ModelVolume &other, TriangleMesh &&mesh) :
        name(other.name), source(other.source), config(other.config), object(object), m_mesh(new TriangleMesh(std::move(mesh))), m_type(other.m_type), m_transformation(other.m_transformation),
        cut_info(other.cut_info), text_configuration(other.text_configuration), emboss_shape(other.emboss_shape)
    {
		assert(this->id().valid()); 
        assert(this->config.id().valid()); 
        assert(this->supported_facets.id().valid());
        assert(this->seam_facets.id().valid());
        assert(this->mmu_segmentation_facets.id().valid());
        assert(this->fuzzy_skin_facets.id().valid());
        assert(this->id() != this->config.id());
        assert(this->id() != this->supported_facets.id());
        assert(this->id() != this->seam_facets.id());
        assert(this->id() != this->mmu_segmentation_facets.id());
        assert(this->id() != this->fuzzy_skin_facets.id());
		assert(this->id() != other.id());
        assert(this->config.id() == other.config.id());
        this->set_material_id(other.material_id());
        this->config.set_new_unique_id();
        if (m_mesh->facets_count() > 1)
            calculate_convex_hull();
		assert(this->config.id().valid()); 
        assert(this->config.id() != other.config.id()); 
        assert(this->supported_facets.id() != other.supported_facets.id());
        assert(this->seam_facets.id() != other.seam_facets.id());
        assert(this->mmu_segmentation_facets.id() != other.mmu_segmentation_facets.id());
        assert(this->fuzzy_skin_facets.id() != other.fuzzy_skin_facets.id());
        assert(this->id() != this->config.id());
        assert(this->supported_facets.empty());
        assert(this->seam_facets.empty());
        assert(this->mmu_segmentation_facets.empty());
        assert(this->fuzzy_skin_facets.empty());
    }

    ModelVolume& operator=(ModelVolume &rhs) = delete;

	friend class cereal::access;
	friend class UndoRedo::StackImpl;
	// Used for deserialization, therefore no IDs are allocated.
	ModelVolume() : ObjectBase(-1), config(-1), supported_facets(-1), seam_facets(-1), mmu_segmentation_facets(-1), fuzzy_skin_facets(-1), object(nullptr) {
		assert(this->id().invalid());
        assert(this->config.id().invalid());
        assert(this->supported_facets.id().invalid());
        assert(this->seam_facets.id().invalid());
        assert(this->mmu_segmentation_facets.id().invalid());
        assert(this->fuzzy_skin_facets.id().invalid());
	}
	template<class Archive> void load(Archive &ar) {
		bool has_convex_hull;
        // BBS: add backup, check modify
        bool mesh_changed = false;
        auto tr = m_transformation;
        ar(name, source, m_mesh, m_type, m_material_id, m_transformation, m_is_splittable, has_convex_hull, cut_info);
        mesh_changed |= !(tr == m_transformation);
        auto t = supported_facets.timestamp();
        cereal::load_by_value(ar, supported_facets);
        mesh_changed |= t != supported_facets.timestamp();
        t = seam_facets.timestamp();
        cereal::load_by_value(ar, seam_facets);
        mesh_changed |= t != seam_facets.timestamp();
        t = mmu_segmentation_facets.timestamp();
        cereal::load_by_value(ar, mmu_segmentation_facets);
        mesh_changed |= t != mmu_segmentation_facets.timestamp();
        cereal::load_by_value(ar, fuzzy_skin_facets);
        mesh_changed |= t != fuzzy_skin_facets.timestamp();
        // NEOTKO_COLORSTITCH_TAG — s139: incluir la pintura ColorStitch (facetas +
        // tabla slot→perfil) en el undo/redo. Antes no se serializaban → el snapshot
        // se tomaba pero al deshacer no se restauraba lo pintado. Pila en-memoria
        // (no formato de fichero); save/load deben mantener el MISMO orden.
        cereal::load_by_value(ar, colorstitch_paint_facets);
        ar(colorstitch_slot_to_profile_id);
        // NEOTKO_TEXTUREBUMP_TAG — Fase 3: same undo/redo treatment as ColorStitch above.
        cereal::load_by_value(ar, texture_bump_paint_facets);
        ar(texture_bump_slot_to_zone_id);
        ar(neotko_print_rank); // NEOTKO_PRINTORDER_TAG 2_49 — same position in save()
        ar(neotko_primitive_recipe); // NEOTKO_PRIMGEN_TAG — same position in save()
        ar(neotko_primitive_script); // NEOTKO_PRIMGEN_TAG — same position in save()
        cereal::load_by_value(ar, config);
        cereal::load(ar, text_configuration);
        cereal::load(ar, emboss_shape);
		assert(m_mesh);
		if (has_convex_hull) {
			cereal::load_optional(ar, m_convex_hull);
			if (! m_convex_hull && ! m_mesh->empty())
				// The convex hull was released from the Undo / Redo stack to conserve memory. Recalculate it.
				this->calculate_convex_hull();
		} else
			m_convex_hull.reset();
        if (mesh_changed && object)
            Slic3r::save_object_mesh(*object);
	}
	template<class Archive> void save(Archive &ar) const {
		bool has_convex_hull = m_convex_hull.get() != nullptr;
        ar(name, source, m_mesh, m_type, m_material_id, m_transformation, m_is_splittable, has_convex_hull, cut_info);
        cereal::save_by_value(ar, supported_facets);
        cereal::save_by_value(ar, seam_facets);
        cereal::save_by_value(ar, mmu_segmentation_facets);
        cereal::save_by_value(ar, fuzzy_skin_facets);
        // NEOTKO_COLORSTITCH_TAG — s139: ver load() — pintura ColorStitch en undo/redo.
        cereal::save_by_value(ar, colorstitch_paint_facets);
        ar(colorstitch_slot_to_profile_id);
        // NEOTKO_TEXTUREBUMP_TAG — Fase 3: see load() above.
        cereal::save_by_value(ar, texture_bump_paint_facets);
        ar(texture_bump_slot_to_zone_id);
        ar(neotko_print_rank); // NEOTKO_PRINTORDER_TAG 2_49 — same position in load()
        ar(neotko_primitive_recipe); // NEOTKO_PRIMGEN_TAG — same position in load()
        ar(neotko_primitive_script); // NEOTKO_PRIMGEN_TAG — same position in load()
        cereal::save_by_value(ar, config);
        cereal::save(ar, text_configuration);
        cereal::save(ar, emboss_shape);
		if (has_convex_hull)
			cereal::save_optional(ar, m_convex_hull);
	}
};

inline void model_volumes_sort_by_id(ModelVolumePtrs &model_volumes)
{
    std::sort(model_volumes.begin(), model_volumes.end(), [](const ModelVolume *l, const ModelVolume *r) { return l->id() < r->id(); });
}

inline const ModelVolume* model_volume_find_by_id(const ModelVolumePtrs &model_volumes, const ObjectID id)
{
    auto it = lower_bound_by_predicate(model_volumes.begin(), model_volumes.end(), [id](const ModelVolume *mv) { return mv->id() < id; });
    return it != model_volumes.end() && (*it)->id() == id ? *it : nullptr;
}

enum ModelInstanceEPrintVolumeState : unsigned char
{
    ModelInstancePVS_Inside,
    ModelInstancePVS_Partly_Outside,
    ModelInstancePVS_Fully_Outside,
    ModelInstanceNum_BedStates
};

// A single instance of a ModelObject.
// Knows the affine transformation of an object.
class ModelInstance final : public ObjectBase
{
private:
    Geometry::Transformation m_transformation;
    Geometry::Transformation m_assemble_transformation;
    Vec3d m_offset_to_assembly{ 0.0, 0.0, 0.0 };
    bool m_assemble_initialized;

public:
    // flag showing the position of this instance with respect to the print volume (set by Print::validate() using ModelObject::check_instances_print_volume_state())
    ModelInstanceEPrintVolumeState print_volume_state;
    // Whether or not this instance is printable
    bool printable;
    bool use_loaded_id_for_label {false};
    int arrange_order = 0; // BBS
    size_t loaded_id = 0; // BBS

    size_t get_labeled_id() const
    {
        if (use_loaded_id_for_label && (loaded_id > 0))
            return loaded_id;
        else
            return id().id;
    }

    ModelObject* get_object() const { return this->object; }

    const Geometry::Transformation& get_transformation() const { return m_transformation; }
    void set_transformation(const Geometry::Transformation& transformation) { m_transformation = transformation; }

    const Geometry::Transformation& get_assemble_transformation() const { return m_assemble_transformation; }
    void set_assemble_transformation(const Geometry::Transformation& transformation) {
        m_assemble_initialized = true;
        m_assemble_transformation = transformation;
    }
    void set_assemble_from_transform(const Transform3d& transform) {
        m_assemble_initialized = true;
        m_assemble_transformation.set_matrix(transform);
    }
    Vec3d get_assemble_offset() const {return m_assemble_transformation.get_offset(); }
    void set_assemble_offset(const Vec3d& offset)
    {
        m_assemble_initialized = true;
        m_assemble_transformation.set_offset(offset);
    }
    void set_assemble_rotation(const Vec3d &rotation) { m_assemble_transformation.set_rotation(rotation); }
    void rotate_assemble(double angle, const Vec3d& axis) {
        m_assemble_transformation.set_rotation(m_assemble_transformation.get_rotation() + Geometry::extract_euler_angles(Eigen::Quaterniond(Eigen::AngleAxisd(angle, axis)).toRotationMatrix()));
    }

    // BBS
    void set_offset_to_assembly(const Vec3d& offset) { m_offset_to_assembly = offset; }
    Vec3d get_offset_to_assembly() const { return m_offset_to_assembly; }

    Vec3d get_offset() const { return m_transformation.get_offset(); }
    double get_offset(Axis axis) const { return m_transformation.get_offset(axis); }

    void set_offset(const Vec3d& offset) { m_transformation.set_offset(offset); }
    void set_offset(Axis axis, double offset) { m_transformation.set_offset(axis, offset); }

    Vec3d get_rotation() const { return m_transformation.get_rotation(); }
    double get_rotation(Axis axis) const { return m_transformation.get_rotation(axis); }

    void set_rotation(const Vec3d& rotation) { m_transformation.set_rotation(rotation); }
    void set_rotation(Axis axis, double rotation) { m_transformation.set_rotation(axis, rotation); }

    // BBS
    void rotate(Matrix3d rotation_matrix) {
        auto rotation = m_transformation.get_rotation_matrix();
        rotation      = rotation_matrix * rotation;
        set_rotation(Geometry::Transformation(rotation).get_rotation());
    }

    Vec3d get_scaling_factor() const { return m_transformation.get_scaling_factor(); }
    double get_scaling_factor(Axis axis) const { return m_transformation.get_scaling_factor(axis); }

    void set_scaling_factor(const Vec3d& scaling_factor) { m_transformation.set_scaling_factor(scaling_factor); }
    void set_scaling_factor(Axis axis, double scaling_factor) { m_transformation.set_scaling_factor(axis, scaling_factor); }

    Vec3d get_mirror() const { return m_transformation.get_mirror(); }
    double get_mirror(Axis axis) const { return m_transformation.get_mirror(axis); }
    bool is_left_handed() const { return m_transformation.is_left_handed(); }

    void set_mirror(const Vec3d& mirror) { m_transformation.set_mirror(mirror); }
    void set_mirror(Axis axis, double mirror) { m_transformation.set_mirror(axis, mirror); }

    // To be called on an external mesh
    void transform_mesh(TriangleMesh* mesh, bool dont_translate = false) const;
    // Transform an external bounding box, thus the resulting bounding box is no more snug.
    BoundingBoxf3 transform_bounding_box(const BoundingBoxf3 &bbox, bool dont_translate = false) const;
    // Transform an external vector.
    Vec3d transform_vector(const Vec3d& v, bool dont_translate = false) const;
    // To be called on an external polygon. It does not translate the polygon, only rotates and scales.
    void transform_polygon(Polygon* polygon) const;

    const Transform3d& get_matrix() const { return m_transformation.get_matrix(); }
    Transform3d get_matrix_no_offset() const { return m_transformation.get_matrix_no_offset(); }

    bool is_printable() const { return object->printable && printable && (print_volume_state == ModelInstancePVS_Inside); }
    bool is_assemble_initialized() { return m_assemble_initialized; }

    //BBS
    double get_auto_brim_width(double deltaT, double adhesion) const;
    double get_auto_brim_width() const;
    // BBS
    Polygon convex_hull_2d();
    void invalidate_convex_hull_2d();

    // Getting the input polygon for arrange
    // We use void* as input type to avoid including Arrange.hpp in Model.hpp.
    void get_arrange_polygon(void *arrange_polygon, const Slic3r::DynamicPrintConfig &config = Slic3r::DynamicPrintConfig()) const;

    // Apply the arrange result on the ModelInstance
    void apply_arrange_result(const Vec2d& offs, double rotation)
    {
        // write the transformation data into the model instance
        set_rotation(Z, rotation);
        set_offset(X, unscale<double>(offs(X)));
        set_offset(Y, unscale<double>(offs(Y)));
        this->object->invalidate_bounding_box();
    }

    ModelInstanceEPrintVolumeState calc_print_volume_state(const BuildVolume& build_volume) const;

protected:
    friend class Print;
    friend class SLAPrint;
    friend class Model;
    friend class ModelObject;

    explicit ModelInstance(const ModelInstance &rhs) = default;
    void     set_model_object(ModelObject *model_object) { object = model_object; }

    ModelInstanceEPrintVolumeState update_print_volume_state(const BuildVolume& build_volume)
    {
        print_volume_state = calc_print_volume_state(build_volume);
        return print_volume_state;
    }

private:
    // Parent object, owning this instance.
    ModelObject* object;
    Polygon convex_hull; // BBS

    // Constructor, which assigns a new unique ID.
    explicit ModelInstance(ModelObject* object) : print_volume_state(ModelInstancePVS_Inside), printable(true), object(object), m_assemble_initialized(false) { assert(this->id().valid()); }
    // Constructor, which assigns a new unique ID.
    explicit ModelInstance(ModelObject *object, const ModelInstance &other) :
        m_transformation(other.m_transformation)
        , m_assemble_transformation(other.m_assemble_transformation)
        , m_offset_to_assembly(other.m_offset_to_assembly)
        , print_volume_state(ModelInstancePVS_Inside)
        , printable(other.printable)
        , object(object)
        , m_assemble_initialized(false) { assert(this->id().valid() && this->id() != other.id()); }

    explicit ModelInstance(ModelInstance &&rhs) = delete;
    ModelInstance& operator=(const ModelInstance &rhs) = delete;
    ModelInstance& operator=(ModelInstance &&rhs) = delete;

	friend class cereal::access;
	friend class UndoRedo::StackImpl;
	// Used for deserialization, therefore no IDs are allocated.
	ModelInstance() : ObjectBase(-1), object(nullptr) { assert(this->id().invalid()); }
    // BBS. Add added members to archive.
    template<class Archive> void serialize(Archive& ar) {
        ar(m_transformation, print_volume_state, printable, m_assemble_transformation, m_offset_to_assembly, m_assemble_initialized);
    }
};


class ModelWipeTower final : public ObjectBase
{
public:
    // BBS: add partplate logic
	std::vector<Vec2d>      positions;
	double 	                rotation;

private:
	friend class cereal::access;
	friend class UndoRedo::StackImpl;
	friend class Model;

    // Constructors to be only called by derived classes.
    // Default constructor to assign a unique ID.
    explicit ModelWipeTower() {}
    // Constructor with ignored int parameter to assign an invalid ID, to be replaced
    // by an existing ID copied from elsewhere.
    explicit ModelWipeTower(int) : ObjectBase(-1) {}
    // Copy constructor copies the ID.
	explicit ModelWipeTower(const ModelWipeTower &cfg) = default;

	// Disabled methods.
	ModelWipeTower(ModelWipeTower &&rhs) = delete;
	ModelWipeTower& operator=(const ModelWipeTower &rhs) = delete;
    ModelWipeTower& operator=(ModelWipeTower &&rhs) = delete;

    // For serialization / deserialization of ModelWipeTower composed into another class into the Undo / Redo stack as a separate object.
    template<typename Archive> void serialize(Archive &ar) { ar(positions, rotation); }
};

// BBS structure stores extruder parameters and speed map of all models
struct ExtruderParams
{
    std::string materialName;
    //std::array<double, BedType::btCount> bedTemp;
    int bedTemp;
    double heatEndTemp;
};

struct GlobalSpeedMap
{
    double perimeterSpeed;
    double externalPerimeterSpeed;
    double infillSpeed;
    double solidInfillSpeed;
    double topSolidInfillSpeed;
    double supportSpeed;
    double smallPerimeterSpeed;
    double maxSpeed;
    Polygon bed_poly;
};

/* Profile data */
class ModelProfileInfo
{
public:
    std::string ProfileTile;
    std::string ProfileCover;
    std::string ProfileDescription;
    std::string ProfileUserId;
    std::string ProfileUserName;
};

/* info in ModelDesignInfo can not changed after initialization */
class ModelDesignInfo
{
public:
    std::string DesignId;               // DisignId for Model
    std::string Designer;               // Designer nickname in utf8
    std::string DesignerUserId;         // Designer user_id string
};

/* info in ModelInfo can be changed after initialization */
class ModelInfo
{
public:
    std::string cover_file;     // utf8 format
    std::string license;        // utf8 format
    std::string description;    // utf8 format
    std::string copyright;      // utf8 format
    std::string model_name;     // utf8 format
    std::string origin;         // utf8 format

    std::map<std::string, std::string> metadata_items; // other meta data items

    void load(ModelInfo &info) {
        this->cover_file    = info.cover_file;
        this->license       = info.license;
        this->description   = info.description;
        this->copyright     = info.copyright;
        this->model_name    = info.model_name;
        this->origin        = info.origin;
        this->metadata_items = info.metadata_items;
    }
};

// The print bed content.
// Description of a triangular model with multiple materials, multiple instances with various affine transformations
// and with multiple modifier meshes.
// A model groups multiple objects, each object having possibly multiple instances,
// all objects may share mutliple materials.
class Model final : public ObjectBase
{
public:
    // Materials are owned by a model and referenced by objects through t_model_material_id.
    // Single material may be shared by multiple models.
    ModelMaterialMap    materials;
    // Objects are owned by a model. Each model may have multiple instances, each instance having its own transformation (shift, scale, rotation).
    ModelObjectPtrs     objects;
    // Wipe tower object.
    ModelWipeTower	wipe_tower;
    // BBS static members store extruder parameters and speed map of all models
    static std::map<size_t, ExtruderParams> extruderParamsMap;
    static GlobalSpeedMap printSpeedMap;

    // DesignInfo of Model
    std::string stl_design_id;
    std::string stl_design_country;
    std::shared_ptr<ModelDesignInfo> design_info = nullptr;
    std::shared_ptr<ModelInfo> model_info = nullptr;
    std::shared_ptr<ModelProfileInfo> profile_info = nullptr;

    //makerlab information
    std::string mk_name;
    std::string mk_version;
    std::vector<std::string> md_name;
    std::vector<std::string> md_value;

    void SetDesigner(std::string designer, std::string designer_user_id) {
        if (design_info == nullptr) {
            design_info = std::make_shared<ModelDesignInfo>();
        }
        design_info->Designer = designer;
        //BBS tips: clean design user id when set designer
        design_info->DesignerUserId = designer_user_id;
    }

    // Extensions for color print
    // CustomGCode::Info custom_gcode_per_print_z;
    //BBS: replace model custom gcode with current plate custom gcode
    int curr_plate_index{ 0 };
    std::map<int, CustomGCode::Info> plates_custom_gcodes; //map<plate_index, CustomGCode::Info>

    const CustomGCode::Info get_curr_plate_custom_gcodes() const {
        if (plates_custom_gcodes.find(curr_plate_index) != plates_custom_gcodes.end()) {
            return plates_custom_gcodes.at(curr_plate_index);
        }
        return CustomGCode::Info();
    }

    // Default constructor assigns a new ID to the model.
    Model() { assert(this->id().valid()); }
    ~Model();

    /* To be able to return an object from own copy / clone methods. Hopefully the compiler will do the "Copy elision" */
    /* (Omits copy and move(since C++11) constructors, resulting in zero - copy pass - by - value semantics). */
    Model(const Model &rhs) : ObjectBase(-1) { assert(this->id().invalid()); this->assign_copy(rhs); assert(this->id().valid()); assert(this->id() == rhs.id()); }
    // BBS: remove explicit, prefer use move constructor in function return model
    Model(Model &&rhs) : ObjectBase(-1) { assert(this->id().invalid()); this->assign_copy(std::move(rhs)); assert(this->id().valid()); assert(this->id() == rhs.id()); }
    Model& operator=(const Model &rhs) { this->assign_copy(rhs); assert(this->id().valid()); assert(this->id() == rhs.id()); return *this; }
    Model& operator=(Model &&rhs) { this->assign_copy(std::move(rhs)); assert(this->id().valid()); assert(this->id() == rhs.id()); return *this; }

    OBJECTBASE_DERIVED_COPY_MOVE_CLONE(Model)

    static Model read_from_step(const std::string&                                      input_file,
                                LoadStrategy                                            options,
                                ImportStepProgressFn                                    stepFn,
                                StepIsUtf8Fn                                            stepIsUtf8Fn,
                                std::function<int(Slic3r::Step&, double&, double&, bool&)>     step_mesh_fn,
                                double                                                  linear_defletion,
                                double                                                  angle_defletion,
                                bool                                                    is_split_compound);

    //BBS: add part plate related logic
    // BBS: backup
    //BBS: is_xxx is used for is_bbs_3mf when loading 3mf, is used for is_inches when loading amf
    static Model read_from_file(
        const std::string& input_file,
        DynamicPrintConfig* config = nullptr, ConfigSubstitutionContext* config_substitutions = nullptr,
        LoadStrategy options = LoadStrategy::AddDefaultInstances, PlateDataPtrs* plate_data = nullptr,
        std::vector<Preset*>* project_presets = nullptr, bool* is_xxx = nullptr, Semver* file_version = nullptr, Import3mfProgressFn proFn = nullptr,
                                ImportstlProgressFn        stlFn                = nullptr,
                                BBLProject *               project              = nullptr,
                                int                        plate_id             = 0,
                                ObjImportColorFn           objFn                = nullptr
                                );
    // BBS
    static bool    obj_import_vertex_color_deal(const std::vector<unsigned char> &vertex_filament_ids, const unsigned char &first_extruder_id, Model *model);
    static bool    obj_import_face_color_deal(const std::vector<unsigned char> &face_filament_ids, const unsigned char &first_extruder_id, Model *model);
    static double findMaxSpeed(const ModelObject* object);
    static double getThermalLength(const ModelVolume* modelVolumePtr);
    static double getThermalLength(const std::vector<ModelVolume*> modelVolumePtrs);
    static Polygon getBedPolygon() { return Model::printSpeedMap.bed_poly; }
    //BBS static functions that update extruder params and speed table
    static void setPrintSpeedTable(const DynamicPrintConfig& config, const PrintConfig& print_config);
    static void setExtruderParams(const DynamicPrintConfig& config, int extruders_count);

    // BBS: backup
    static Model read_from_archive(
        const std::string& input_file,
        DynamicPrintConfig* config, ConfigSubstitutionContext* config_substitutions, En3mfType& out_file_type,
        LoadStrategy options = LoadStrategy::AddDefaultInstances, PlateDataPtrs* plate_data = nullptr, std::vector<Preset*>* project_presets = nullptr, Semver* file_version = nullptr, Import3mfProgressFn proFn = nullptr, BBLProject* project = nullptr);

    // Add a new ModelObject to this Model, generate a new ID for this ModelObject.
    ModelObject* add_object();
    ModelObject* add_object(const char *name, const char *path, const TriangleMesh &mesh);
    ModelObject* add_object(const char *name, const char *path, TriangleMesh &&mesh);
    ModelObject* add_object(const ModelObject &other);
    /**
     * @brief Initializes newly created objects as one assembly-view layout batch.
     * @param modelObjects Objects owned by this model, in their desired layout order.
     *        Invalid objects and instances are skipped.
     */
    void InitializeAssemblyPositions(const ModelObjectPtrs& modelObjects);
    void         delete_object(size_t idx);
    bool         delete_object(ObjectID id);
    bool         delete_object(ModelObject* object);
    void         clear_objects();
    // BBS: backup, reuse objects
    void         collect_reusable_objects(std::vector<ObjectBase *> & objects);
    void         set_object_backup_id(ModelObject const & object, int uuid);
    int          get_object_backup_id(ModelObject const & object); // generate new if needed
    int          get_object_backup_id(ModelObject const & object) const; // generate new if needed

    ModelMaterial* add_material(t_model_material_id material_id);
    ModelMaterial* add_material(t_model_material_id material_id, const ModelMaterial &other);
    ModelMaterial* get_material(t_model_material_id material_id) {
        ModelMaterialMap::iterator i = this->materials.find(material_id);
        return (i == this->materials.end()) ? nullptr : i->second;
    }

    void          delete_material(t_model_material_id material_id);
    void          clear_materials();
    bool          add_default_instances();
    // Returns approximate axis aligned bounding box of this model.
    BoundingBoxf3 bounding_box_approx() const;
    // Returns exact axis aligned bounding box of this model.
    BoundingBoxf3 bounding_box_exact() const;
    /**
     * @brief Calculates the assembly-view bounding box for this model.
     * @param excludedObjects Objects to exclude from the result.
     * @return The merged assembly-view bounding box.
     */
    BoundingBoxf3 CalculateAssemblyBoundingBox(const ModelObjectPtrs& excludedObjects = {}) const;
    // Return maximum height of all printable objects.
    double        max_z() const;
    // Set the print_volume_state of PrintObject::instances,
    // return total number of printable objects.
    unsigned int  update_print_volume_state(const BuildVolume &build_volume);
    // Returns true if any ModelObject was modified.
    bool 		  center_instances_around_point(const Vec2d &point);
    void 		  translate(coordf_t x, coordf_t y, coordf_t z) { for (ModelObject *o : this->objects) o->translate(x, y, z); }
    TriangleMesh  mesh() const;

    // Croaks if the duplicated objects do not fit the print bed.
    void duplicate_objects_grid(size_t x, size_t y, coordf_t dist);

    bool 		  looks_like_multipart_object() const;
    void 		  convert_multipart_object(unsigned int max_extruders);
    bool          looks_like_imperial_units() const;
    void          convert_from_imperial_units(bool only_small_volumes);
    bool          looks_like_saved_in_meters() const;
    void          convert_from_meters(bool only_small_volumes);
    int           removed_objects_with_zero_volume();

    // Ensures that the min z of the model is not negative
    void 		  adjust_min_z();

    void 		  print_info() const { for (const ModelObject *o : this->objects) o->print_info(); }

    // Propose an output file name & path based on the first printable object's name and source input file's path.
    std::string   propose_export_file_name_and_path() const;
    // Propose an output path, replace extension. The new_extension shall contain the initial dot.
    std::string   propose_export_file_name_and_path(const std::string &new_extension) const;
    //BBS: add auxiliary files temp path
    std::string   get_auxiliary_file_temp_path();

    // BBS: backup
    std::string   get_backup_path();
    std::string   get_backup_path(const std::string &sub_path);
    void          set_backup_path(const std::string &path);
    void          load_from(Model & model);
    bool          is_need_backup() { return need_backup;  }
    void          set_need_backup();
    void          remove_backup_path_if_exist();

    // Checks if any of objects is painted using the fdm support painting gizmo.
    bool          is_fdm_support_painted() const;
    // Checks if any of objects is painted using the seam painting gizmo.
    bool          is_seam_painted() const;
    // Checks if any of objects is painted using the multi-material painting gizmo.
    bool          is_mm_painted() const;
    // Checks if any of objects is painted using the fuzzy skin painting gizmo.
    bool          is_fuzzy_skin_painted() const;

    std::unique_ptr<CalibPressureAdvancePattern> calib_pa_pattern;

private:
    explicit Model(int) : ObjectBase(-1)
        {
        assert(this->id().invalid());
    }
	void assign_new_unique_ids_recursive();
	void update_links_bottom_up_recursive();

	friend class cereal::access;
	friend class UndoRedo::StackImpl;
    template<class Archive> void load(Archive& ar) {
        Internal::StaticSerializationWrapper<ModelWipeTower> wipe_tower_wrapper(wipe_tower);
        ar(materials, objects, wipe_tower_wrapper);
    }
    template<class Archive> void save(Archive& ar) const {
        Internal::StaticSerializationWrapper<ModelWipeTower const> wipe_tower_wrapper(wipe_tower);
        ar(materials, objects, wipe_tower_wrapper);
    }

    //BBS: add aux temp directory
    // BBS: backup
    std::string backup_path;
    bool need_backup = false;
    std::map<int, int> object_backup_id_map; // ObjectId -> backup id;
    int next_object_backup_id = 1;
};

#undef OBJECTBASE_DERIVED_COPY_MOVE_CLONE
#undef OBJECTBASE_DERIVED_PRIVATE_COPY_MOVE

// Test whether the two models contain the same number of ModelObjects with the same set of IDs
// ordered in the same order. In that case it is not necessary to kill the background processing.
bool model_object_list_equal(const Model &model_old, const Model &model_new);

// Test whether the new model is just an extension of the old model (new objects were added
// to the end of the original list. In that case it is not necessary to kill the background processing.
bool model_object_list_extended(const Model &model_old, const Model &model_new);

// Test whether the new ModelObject contains a different set of volumes (or sorted in a different order)
// than the old ModelObject.
bool model_volume_list_changed(const ModelObject &model_object_old, const ModelObject &model_object_new, const ModelVolumeType type);
bool model_volume_list_changed(const ModelObject &model_object_old, const ModelObject &model_object_new, const std::initializer_list<ModelVolumeType> &types);

// Test whether the now ModelObject has newer custom supports data than the old one.
// The function assumes that volumes list is synchronized.
bool model_custom_supports_data_changed(const ModelObject& mo, const ModelObject& mo_new);
// NEOTKO_SUPPORTZONES_TAG s286 F3 — T3: did the recipe of any SUPPORT_ENFORCER volume change?
// Only valid when the support volume LIST is unchanged (same ids, same order); the caller must
// check model_volume_list_changed() first, which is what PrintApply's supports_differ already is.
bool model_support_volume_config_changed(const ModelObject& mo, const ModelObject& mo_new);

// Test whether the now ModelObject has newer custom seam data than the old one.
// The function assumes that volumes list is synchronized.
bool model_custom_seam_data_changed(const ModelObject& mo, const ModelObject& mo_new);

// Test whether the now ModelObject has newer MMU segmentation data than the old one.
// The function assumes that volumes list is synchronized.
extern bool model_mmu_segmentation_data_changed(const ModelObject& mo, const ModelObject& mo_new);

// Test whether the now ModelObject has newer fuzzy skin data than the old one.
// The function assumes that volumes list is synchronized.
extern bool model_fuzzy_skin_data_changed(const ModelObject &mo, const ModelObject &mo_new);

// NEOTKO_PROFILE_TAG — Test whether the new ModelObject has newer ColorStitch painter
// data (facets, slot table, or referenced profile content) than the old one.
extern bool model_colorstitch_paint_data_changed(const ModelObject& mo, const ModelObject& mo_new);

// NEOTKO_STICKER_TAG — returns true if the sticker pile differs (order, transform,
// profile, svg) OR the CONTENT of a referenced profile changed (same fingerprint
// mechanism as the painted path). Wired into the same PrintApply OR as paint.
extern bool model_colorstitch_sticker_data_changed(const ModelObject& mo, const ModelObject& mo_new);

// NEOTKO_TEXTUREBUMP_TAG — Fase 3: same role as model_colorstitch_paint_data_changed above, own
// canvas (texture_bump_paint_facets / texture_bump_slot_to_zone_id / TextureBumpZoneManager).
extern bool model_texture_bump_paint_data_changed(const ModelObject& mo, const ModelObject& mo_new);

// NEOTKO_TEXTUREBUMP_TAG — Fase 4.2: base (non-painted) Texture Bump projection-plane transform,
// separate from the painted-zone path above (zones carry their own plane_transform, compared via
// the existing TextureBumpConfig hash/equality, no new detector needed there).
extern bool model_texture_bump_transform_changed(const ModelObject& mo, const ModelObject& mo_new);

bool model_brim_points_data_changed(const ModelObject& mo, const ModelObject& mo_new);

// If the model has multi-part objects, then it is currently not supported by the SLA mode.
// Either the model cannot be loaded, or a SLA printer has to be activated.
bool model_has_multi_part_objects(const Model &model);
// If the model has advanced features, then it cannot be processed in simple mode.
bool model_has_advanced_features(const Model &model);

#ifndef NDEBUG
// Verify whether the IDs of Model / ModelObject / ModelVolume / ModelInstance / ModelMaterial are valid and unique.
void check_model_ids_validity(const Model &model);
void check_model_ids_equal(const Model &model1, const Model &model2);
#endif /* NDEBUG */

static const float SINKING_Z_THRESHOLD = -0.001f;
static const double SINKING_MIN_Z_THRESHOLD = 0.05;

} // namespace Slic3r

namespace cereal
{
    template <class Archive> struct specialize<Archive, Slic3r::ModelVolume, cereal::specialization::member_load_save> {};
    // BBS: backup
    template <class Archive> struct specialize<Archive, Slic3r::Model, cereal::specialization::member_load_save> {};
    template <class Archive> struct specialize<Archive, Slic3r::ModelObject, cereal::specialization::member_load_save> {};
    template <class Archive> struct specialize<Archive, Slic3r::ModelConfigObject, cereal::specialization::member_serialize> {};
}

#endif /* slic3r_Model_hpp_ */
