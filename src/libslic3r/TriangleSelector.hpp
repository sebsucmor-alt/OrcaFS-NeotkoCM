#ifndef libslic3r_TriangleSelector_hpp_
#define libslic3r_TriangleSelector_hpp_

// #define PRUSASLICER_TRIANGLE_SELECTOR_DEBUG


#include <cfloat>
#include <functional>
#include "Point.hpp"
#include "TriangleMesh.hpp"
#include "PolygonMask2D.hpp" // NEOTKO_SVGDECAL_TAG
#include <memory>

namespace Slic3r {

enum class EnforcerBlockerType : int16_t {
    // Maximum is 3. The value is serialized in TriangleSelector into 2 bits.
    NONE      = 0,
    ENFORCER  = 1,
    BLOCKER   = 2,
    // For the fuzzy skin, we use just two values (NONE and FUZZY_SKIN).
    FUZZY_SKIN = ENFORCER,
    // Extruder states are serialized using a 2-bit prefix plus one or more 4-bit nibbles.
    // This allows more than 16 painted states while keeping backward compatibility.
    Extruder1 = ENFORCER,
    Extruder2 = BLOCKER,
    Extruder3,
    Extruder4,
    Extruder5,
    Extruder6,
    Extruder7,
    Extruder8,
    Extruder9,
    Extruder10,
    Extruder11,
    Extruder12,
    Extruder13,
    Extruder14,
    Extruder15,
    Extruder16,
    ExtruderMax = 255
};

// Type alias for the state mapping array to improve code readability
using EnforcerBlockerStateMap = std::array<EnforcerBlockerType, (size_t)EnforcerBlockerType::ExtruderMax + 1>;

// Following class holds information about selected triangles. It also has power
// to recursively subdivide the triangles and make the selection finer.
class TriangleSelector
{
protected:
    class Triangle;
    struct Vertex;

public:
    enum CursorType {
        CIRCLE,
        SPHERE,
        POINTER,
        // BBS
        HEIGHT_RANGE,
        GAP_FILL,
    };

    struct ClippingPlane
    {
        Vec3f normal;
        float offset;
        ClippingPlane() : normal{0.f, 0.f, 1.f}, offset{FLT_MAX} {};
        explicit ClippingPlane(const std::array<float, 4> &clp) : normal{clp[0], clp[1], clp[2]}, offset{clp[3]} {}

        bool is_active() const { return offset != FLT_MAX; }

        bool is_mesh_point_clipped(const Vec3f &point) const { return normal.dot(point) - offset > 0.f; }
    };

    class Cursor
    {
    public:
        Cursor()          = delete;
        virtual ~Cursor() = default;

        bool is_pointer_in_triangle(const Triangle &tr, const std::vector<Vertex> &vertices) const;

        virtual bool is_mesh_point_inside(const Vec3f &point) const = 0;
        virtual bool is_pointer_in_triangle(const Vec3f &p1, const Vec3f &p2, const Vec3f &p3) const = 0;
        virtual int  vertices_inside(const Triangle &tr, const std::vector<Vertex> &vertices) const;
        virtual bool is_edge_inside_cursor(const Triangle &tr, const std::vector<Vertex> &vertices) const = 0;
        virtual bool is_facet_visible(int facet_idx, const std::vector<Vec3f> &face_normals) const = 0;

        // NEOTKO_PAINTERPRO_TAG — select_triangle_recursive() short-circuits "all 3 vertices
        // inside => paint whole triangle, skip subdivision". That implication only holds for
        // CONVEX cursor shapes (circle, sphere, capsule, rectangle, height range). A concave
        // screen polygon (F4) can poke a notch into a triangle's interior while all 3 of its
        // vertices stay inside — PolygonProjectionCursor overrides this to false so the
        // selection falls back to boundary-aware subdivision in that case.
        virtual bool all_vertices_inside_implies_whole_triangle_inside() const { return true; }

        static bool is_facet_visible(const Cursor &cursor, int facet_idx, const std::vector<Vec3f> &face_normals);

        // NEOTKO_PAINTERPRO_TAG — Painter Pro Mode F5 (commit 4): optional occlusion test, mesh
        // coords -> true if the camera really sees that point (nothing of the object in front of
        // it). is_facet_visible() above only rejects back faces; a front face hidden behind
        // another part of the object (inside of a ring, a wall behind a handle) passed and the
        // screen-space masks painted "through" it. Only the Rectangle/Polygon projection cursors
        // use it; it's empty (= everything seen) everywhere else.
        using VisibilityTest = std::function<bool(const Vec3f &)>;
        void set_visibility_test(VisibilityTest test) { m_visibility_test = std::move(test); }
        bool is_point_seen(const Vec3f &point) const { return !m_visibility_test || m_visibility_test(point); }
        bool has_visibility_test() const { return bool(m_visibility_test); }

    protected:
        explicit Cursor(const Vec3f &source_, float radius_world, const Transform3d &trafo_, const ClippingPlane &clipping_plane_);

        Transform3f trafo;
        Vec3f       source;

        bool        uniform_scaling;
        Transform3f trafo_normal;
        float       radius;
        float       radius_sqr;
        Vec3f       dir = Vec3f(0.f, 0.f, 0.f);

        ClippingPlane clipping_plane; // Clipping plane to limit painting to not clipped facets only

        VisibilityTest m_visibility_test;

        friend TriangleSelector;
    };

    class SinglePointCursor : public Cursor
    {
    public:
        SinglePointCursor()           = delete;
        ~SinglePointCursor() override = default;

        bool is_pointer_in_triangle(const Vec3f &p1, const Vec3f &p2, const Vec3f &p3) const override;

        static std::unique_ptr<Cursor> cursor_factory(const Vec3f &center, const Vec3f &camera_pos, const float cursor_radius, const CursorType cursor_type, const Transform3d &trafo_matrix, const ClippingPlane &clipping_plane)
        {
            assert(cursor_type == TriangleSelector::CursorType::CIRCLE || cursor_type == TriangleSelector::CursorType::SPHERE);
            if (cursor_type == TriangleSelector::CursorType::SPHERE)
                return std::make_unique<TriangleSelector::Sphere>(center, camera_pos, cursor_radius, trafo_matrix, clipping_plane);
            else
                return std::make_unique<TriangleSelector::Circle>(center, camera_pos, cursor_radius, trafo_matrix, clipping_plane);
        }

        static std::unique_ptr<Cursor> cursor_factory(float z_world, const Vec3f& camera_pos, const float height, const Transform3d& trafo_matrix, const ClippingPlane& clipping_plane)
        {
            return std::make_unique<TriangleSelector::HeightRange>(z_world, camera_pos, height, trafo_matrix, clipping_plane);
        }

    protected:
        explicit SinglePointCursor(const Vec3f &center_, const Vec3f &source_, float radius_world, const Transform3d &trafo_, const ClippingPlane &clipping_plane_);

        Vec3f center;
    };

    class DoublePointCursor : public Cursor
    {
    public:
        DoublePointCursor()           = delete;
        ~DoublePointCursor() override = default;

        bool is_pointer_in_triangle(const Vec3f &p1, const Vec3f &p2, const Vec3f &p3) const override;

        static std::unique_ptr<Cursor> cursor_factory(const Vec3f &first_center, const Vec3f &second_center, const Vec3f &camera_pos, const float cursor_radius, const CursorType cursor_type, const Transform3d &trafo_matrix, const ClippingPlane &clipping_plane)
        {
            assert(cursor_type == TriangleSelector::CursorType::CIRCLE || cursor_type == TriangleSelector::CursorType::SPHERE);
            if (cursor_type == TriangleSelector::CursorType::SPHERE)
                return std::make_unique<TriangleSelector::Capsule3D>(first_center, second_center, camera_pos, cursor_radius, trafo_matrix, clipping_plane);
            else
                return std::make_unique<TriangleSelector::Capsule2D>(first_center, second_center, camera_pos, cursor_radius, trafo_matrix, clipping_plane);
        }

    protected:
        explicit DoublePointCursor(const Vec3f &first_center_, const Vec3f &second_center_, const Vec3f &source_, float radius_world, const Transform3d &trafo_, const ClippingPlane &clipping_plane_);

        Vec3f first_center;
        Vec3f second_center;
    };

    class Sphere : public SinglePointCursor
    {
    public:
        Sphere() = delete;
        explicit Sphere(const Vec3f &center_, const Vec3f &source_, float radius_world, const Transform3d &trafo_, const ClippingPlane &clipping_plane_)
            : SinglePointCursor(center_, source_, radius_world, trafo_, clipping_plane_){};
        ~Sphere() override = default;

        bool is_mesh_point_inside(const Vec3f &point) const override;
        bool is_edge_inside_cursor(const Triangle &tr, const std::vector<Vertex> &vertices) const override;
        bool is_facet_visible(int facet_idx, const std::vector<Vec3f> &face_normals) const override { return true; }
    };

    class Circle : public SinglePointCursor
    {
    public:
        Circle() = delete;
        explicit Circle(const Vec3f &center_, const Vec3f &source_, float radius_world, const Transform3d &trafo_, const ClippingPlane &clipping_plane_)
            : SinglePointCursor(center_, source_, radius_world, trafo_, clipping_plane_){};
        ~Circle() override = default;

        bool is_mesh_point_inside(const Vec3f &point) const override;
        bool is_edge_inside_cursor(const Triangle &tr, const std::vector<Vertex> &vertices) const override;
        bool is_facet_visible(int facet_idx, const std::vector<Vec3f> &face_normals) const override
        {
            return TriangleSelector::Cursor::is_facet_visible(*this, facet_idx, face_normals);
        }
    };

    // BBS
    class HeightRange : public SinglePointCursor
    {
    public:
        HeightRange() = delete;
        // BBS: set cursor_radius to 0.1 for high smooth edge
        explicit HeightRange(float z_world_, const Vec3f& source_, float height_, const Transform3d& trafo_, const ClippingPlane& clipping_plane_)
            : SinglePointCursor(Vec3f(0.f, 0.f, 0.f), source_, 1.f, trafo_, clipping_plane_), m_z_world(z_world_), m_height(height_) {}
        ~HeightRange() override = default;

        bool is_pointer_in_triangle(const Vec3f& p1, const Vec3f& p2, const Vec3f& p3) const override;
        bool is_mesh_point_inside(const Vec3f& point) const override;
        bool is_edge_inside_cursor(const Triangle& tr, const std::vector<Vertex>& vertices) const override;
        bool is_facet_visible(int facet_idx, const std::vector<Vec3f>& face_normals) const override
        {
            return true;
        }
    private:
        float m_z_world;
        float m_height;
    };

    class Capsule3D : public DoublePointCursor
    {
    public:
        Capsule3D() = delete;
        explicit Capsule3D(const Vec3f &first_center_, const Vec3f &second_center_, const Vec3f &source_, float radius_world, const Transform3d &trafo_, const ClippingPlane &clipping_plane_)
            : TriangleSelector::DoublePointCursor(first_center_, second_center_, source_, radius_world, trafo_, clipping_plane_)
        {}
        ~Capsule3D() override = default;

        bool is_mesh_point_inside(const Vec3f &point) const override;
        bool is_edge_inside_cursor(const Triangle &tr, const std::vector<Vertex> &vertices) const override;
        bool is_facet_visible(int facet_idx, const std::vector<Vec3f> &face_normals) const override { return true; }
    };

    class Capsule2D : public DoublePointCursor
    {
    public:
        Capsule2D() = delete;
        explicit Capsule2D(const Vec3f &first_center_, const Vec3f &second_center_, const Vec3f &source_, float radius_world, const Transform3d &trafo_, const ClippingPlane &clipping_plane_)
            : TriangleSelector::DoublePointCursor(first_center_, second_center_, source_, radius_world, trafo_, clipping_plane_)
        {}
        ~Capsule2D() override = default;

        bool is_mesh_point_inside(const Vec3f &point) const override;
        bool is_edge_inside_cursor(const Triangle &tr, const std::vector<Vertex> &vertices) const override;
        bool is_facet_visible(int facet_idx, const std::vector<Vec3f> &face_normals) const override
        {
            return TriangleSelector::Cursor::is_facet_visible(*this, facet_idx, face_normals);
        }
    };

    // NEOTKO_PAINTERPRO_TAG — Painter Pro Mode F4, Sesion A (docs/FUTURE/PAINTER_PROMODE_PLAN.md):
    // masks a screen-space axis-aligned rectangle instead of a 3D radius. Reuses SinglePointCursor's
    // uniform/non-uniform scaling dance for `dir` (facet visibility only) but does its own camera
    // projection for is_mesh_point_inside/is_edge_inside_cursor, since a rectangle spanning much of
    // the screen can't be approximated as "distance to a single ray" the way Circle/Sphere are.
    class RectangleProjectionCursor : public SinglePointCursor
    {
    public:
        RectangleProjectionCursor() = delete;
        ~RectangleProjectionCursor() override = default;

        // camera_pos_mesh / camera_target_mesh: raw mesh-local points (same convention as
        // source_/center_ elsewhere) — a point at the camera and a second point one unit further
        // along the view direction, used only to derive `dir` for the facet-visibility test.
        // view_projection_matrix: camera projection * view, world space -> clip space.
        // rect_min/rect_max: screen-space rectangle bounds in pixels (Y down, matches mouse coords).
        explicit RectangleProjectionCursor(const Vec3f &camera_pos_mesh, const Vec3f &camera_target_mesh,
                                            const Matrix4d &view_projection_matrix, const std::array<int, 4> &viewport,
                                            const Vec2f &rect_min, const Vec2f &rect_max,
                                            const Transform3d &trafo_, const ClippingPlane &clipping_plane_)
            : SinglePointCursor(camera_target_mesh, camera_pos_mesh, 1.f, trafo_, clipping_plane_)
            , m_view_projection_matrix(view_projection_matrix)
            , m_viewport(viewport)
            , m_rect_min(rect_min)
            , m_rect_max(rect_max)
        {}

        static std::unique_ptr<Cursor> cursor_factory(const Vec3f &camera_pos_mesh, const Vec3f &camera_target_mesh,
                                                       const Matrix4d &view_projection_matrix, const std::array<int, 4> &viewport,
                                                       const Vec2f &rect_min, const Vec2f &rect_max,
                                                       const Transform3d &trafo_matrix, const ClippingPlane &clipping_plane)
        {
            return std::make_unique<TriangleSelector::RectangleProjectionCursor>(camera_pos_mesh, camera_target_mesh,
                view_projection_matrix, viewport, rect_min, rect_max, trafo_matrix, clipping_plane);
        }

        bool is_mesh_point_inside(const Vec3f &point) const override;
        // True when the rectangle sits entirely inside the projected triangle (no vertex inside,
        // no edge crossing — the "swallowed by one huge facet" case): tested by checking the
        // rectangle's corners against the projected triangle.
        bool is_pointer_in_triangle(const Vec3f &p1, const Vec3f &p2, const Vec3f &p3) const override;
        bool is_edge_inside_cursor(const Triangle &tr, const std::vector<Vertex> &vertices) const override;
        bool is_facet_visible(int facet_idx, const std::vector<Vec3f> &face_normals) const override
        {
            return TriangleSelector::Cursor::is_facet_visible(*this, facet_idx, face_normals);
        }
        // With an occlusion test the "rectangle" seen on the object has holes (whatever is hidden),
        // so it's no longer convex - same reasoning as PolygonProjectionCursor.
        bool all_vertices_inside_implies_whole_triangle_inside() const override { return !has_visibility_test(); }

    private:
        bool project_to_screen(const Vec3f &mesh_point, Vec2f &out_screen) const;

        Matrix4d            m_view_projection_matrix;
        std::array<int, 4>  m_viewport;
        Vec2f               m_rect_min;
        Vec2f               m_rect_max;
    };

    // NEOTKO_PAINTERPRO_TAG — Painter Pro Mode F4, Sesion B (docs/FUTURE/PAINTER_PROMODE_PLAN.md):
    // same idea as RectangleProjectionCursor but for an arbitrary closed polygon instead of a 4
    // corner box. Kept as an independent sibling (not a refactor of RectangleProjectionCursor,
    // which already shipped and is build-verified) to avoid touching working code.
    class PolygonProjectionCursor : public SinglePointCursor
    {
    public:
        PolygonProjectionCursor() = delete;
        ~PolygonProjectionCursor() override = default;

        // polygon: screen-space vertices in pixels (Y down, matches mouse coords), closed
        // implicitly (last vertex connects back to the first). Must have >= 3 points.
        explicit PolygonProjectionCursor(const Vec3f &camera_pos_mesh, const Vec3f &camera_target_mesh,
                                          const Matrix4d &view_projection_matrix, const std::array<int, 4> &viewport,
                                          std::vector<Vec2f> polygon,
                                          const Transform3d &trafo_, const ClippingPlane &clipping_plane_)
            : SinglePointCursor(camera_target_mesh, camera_pos_mesh, 1.f, trafo_, clipping_plane_)
            , m_view_projection_matrix(view_projection_matrix)
            , m_viewport(viewport)
            , m_polygon(std::move(polygon))
        {
            assert(m_polygon.size() >= 3);
        }

        static std::unique_ptr<Cursor> cursor_factory(const Vec3f &camera_pos_mesh, const Vec3f &camera_target_mesh,
                                                       const Matrix4d &view_projection_matrix, const std::array<int, 4> &viewport,
                                                       std::vector<Vec2f> polygon,
                                                       const Transform3d &trafo_matrix, const ClippingPlane &clipping_plane)
        {
            return std::make_unique<TriangleSelector::PolygonProjectionCursor>(camera_pos_mesh, camera_target_mesh,
                view_projection_matrix, viewport, std::move(polygon), trafo_matrix, clipping_plane);
        }

        bool is_mesh_point_inside(const Vec3f &point) const override;
        // True when the polygon's boundary reaches into the projected triangle without being
        // caught by the vertex/edge tests: any polygon vertex inside the triangle (a notch or a
        // whole small polygon swallowed by one huge facet) or any polygon edge crossing a
        // triangle edge. Consulted both when seeding select_patch() and — critically — by the
        // all-3-vertices-inside guard below, which is what resolves concave notches.
        bool is_pointer_in_triangle(const Vec3f &p1, const Vec3f &p2, const Vec3f &p3) const override;
        bool is_edge_inside_cursor(const Triangle &tr, const std::vector<Vertex> &vertices) const override;
        bool is_facet_visible(int facet_idx, const std::vector<Vec3f> &face_normals) const override
        {
            return TriangleSelector::Cursor::is_facet_visible(*this, facet_idx, face_normals);
        }
        // A concave polygon can cut a notch through a triangle whose 3 vertices are all inside —
        // see the base-class comment. Makes select_triangle_recursive() double-check with
        // is_pointer_in_triangle() before painting a "fully inside" triangle without subdividing.
        bool all_vertices_inside_implies_whole_triangle_inside() const override { return false; }

    private:
        bool project_to_screen(const Vec3f &mesh_point, Vec2f &out_screen) const;

        Matrix4d            m_view_projection_matrix;
        std::array<int, 4>  m_viewport;
        std::vector<Vec2f>  m_polygon;
    };

    // NEOTKO_SVGDECAL_TAG — F1 (docs/WIP/SVG_DECALS_PROPAINTER_PLAN.md): screen-space mask made of
    // several rings with holes (an SVG), painted in ONE select_patch() pass. Same tests as
    // PolygonProjectionCursor, but (1) every query goes through PolygonMask2D's grid instead of
    // walking all the edges, and (2) the cheap geometric test runs first: occlusion rays are only
    // cast for triangles that actually touch the mask. Holes stay unpainted (they are not painted
    // with NONE afterwards, which also wiped paint that was already there).
    class PolygonSetProjectionCursor : public SinglePointCursor
    {
    public:
        PolygonSetProjectionCursor() = delete;
        ~PolygonSetProjectionCursor() override = default;

        // mask: screen-space rings in pixels (Y down, matches mouse coords), shared by every mesh.
        explicit PolygonSetProjectionCursor(const Vec3f &camera_pos_mesh, const Vec3f &camera_target_mesh,
                                             const Matrix4d &view_projection_matrix, const std::array<int, 4> &viewport,
                                             std::shared_ptr<const PolygonMask2D> mask,
                                             const Transform3d &trafo_, const ClippingPlane &clipping_plane_)
            : SinglePointCursor(camera_target_mesh, camera_pos_mesh, 1.f, trafo_, clipping_plane_)
            , m_view_projection_matrix(view_projection_matrix)
            , m_viewport(viewport)
            , m_mask(std::move(mask))
        {
            assert(m_mask);
        }

        static std::unique_ptr<Cursor> cursor_factory(const Vec3f &camera_pos_mesh, const Vec3f &camera_target_mesh,
                                                       const Matrix4d &view_projection_matrix, const std::array<int, 4> &viewport,
                                                       std::shared_ptr<const PolygonMask2D> mask,
                                                       const Transform3d &trafo_matrix, const ClippingPlane &clipping_plane)
        {
            return std::make_unique<TriangleSelector::PolygonSetProjectionCursor>(camera_pos_mesh, camera_target_mesh,
                view_projection_matrix, viewport, std::move(mask), trafo_matrix, clipping_plane);
        }

        bool is_mesh_point_inside(const Vec3f &point) const override;
        bool is_pointer_in_triangle(const Vec3f &p1, const Vec3f &p2, const Vec3f &p3) const override;
        bool is_edge_inside_cursor(const Triangle &tr, const std::vector<Vertex> &vertices) const override;
        bool is_facet_visible(int facet_idx, const std::vector<Vec3f> &face_normals) const override
        {
            return m_any_facing || TriangleSelector::Cursor::is_facet_visible(*this, facet_idx, face_normals);
        }
        // NEOTKO_SVGDECAL_TAG — F3 "through": facets facing away from the eye are painted too.
        void set_any_facing(bool on) { m_any_facing = on; }
        // Concave and holed: 3 vertices inside never proves the whole triangle is inside.
        bool all_vertices_inside_implies_whole_triangle_inside() const override { return false; }

    private:
        bool project_to_screen(const Vec3f &mesh_point, Vec2f &out_screen) const;

        Matrix4d                              m_view_projection_matrix;
        std::array<int, 4>                    m_viewport;
        std::shared_ptr<const PolygonMask2D>  m_mask;
        bool                                  m_any_facing = false;
    };

    struct TriangleBitStreamMapping
    {
        // Index of the triangle to which we assign the bitstream containing splitting information.
        int triangle_idx        = -1;
        // Index of the first bit of the bitstream assigned to this triangle.
        int bitstream_start_idx = -1;

        TriangleBitStreamMapping() = default;
        explicit TriangleBitStreamMapping(int triangleIdx, int bitstreamStartIdx) : triangle_idx(triangleIdx), bitstream_start_idx(bitstreamStartIdx) {}

        friend bool operator==(const TriangleBitStreamMapping &lhs, const TriangleBitStreamMapping &rhs) { return lhs.triangle_idx == rhs.triangle_idx && lhs.bitstream_start_idx == rhs.bitstream_start_idx; }
        friend bool operator!=(const TriangleBitStreamMapping &lhs, const TriangleBitStreamMapping &rhs) { return !(lhs == rhs); }

    private:
        friend class cereal::access;
        template<class Archive> void serialize(Archive &ar) { ar(triangle_idx, bitstream_start_idx); }
    };

    struct TriangleSplittingData {
        // Vector of triangles and its indexes to the bitstream.
        std::vector<TriangleBitStreamMapping> triangles_to_split;
        // Bit stream containing splitting information.
        std::vector<bool>                     bitstream;
        // Array indicating which triangle state types are used (encoded inside bitstream).
        std::vector<bool>                     used_states { std::vector<bool>(static_cast<size_t>(EnforcerBlockerType::ExtruderMax) + 1, false) };

        TriangleSplittingData() = default;

        friend bool operator==(const TriangleSplittingData &lhs, const TriangleSplittingData &rhs) {
            return lhs.triangles_to_split == rhs.triangles_to_split
                && lhs.bitstream          == rhs.bitstream
                && lhs.used_states        == rhs.used_states;
        }

        friend bool operator!=(const TriangleSplittingData &lhs, const TriangleSplittingData &rhs) { return !(lhs == rhs); }

        // Reset all used states before they are recomputed based on the bitstream.
        void reset_used_states() {
            used_states.resize(static_cast<size_t>(EnforcerBlockerType::ExtruderMax) + 1, false);
            std::fill(used_states.begin(), used_states.end(), false);
        }

        // Update used states based on the bitstream. It just iterated over the bitstream from the bitstream_start_idx till the end.
        void update_used_states(size_t bitstream_start_idx);

    private:
        friend class cereal::access;
        template<class Archive> void serialize(Archive &ar) { ar(triangles_to_split, bitstream, used_states); }
    };

    std::pair<std::vector<Vec3i32>, std::vector<Vec3i32>> precompute_all_neighbors() const;
    void precompute_all_neighbors_recursive(int facet_idx, const Vec3i32 &neighbors, const Vec3i32 &neighbors_propagated, std::vector<Vec3i32> &neighbors_out, std::vector<Vec3i32> &neighbors_normal_out) const;

    // Set a limit to the edge length, below which the edge will not be split by select_patch().
    // Called by select_patch() internally. Made public for debugging purposes, see TriangleSelectorGUI::render_debug().
    void set_edge_limit(float edge_limit);

    // NEOTKO_PAINTERPRO_TAG — Pro Mode "brush precision": divides the edge_limit that
    // select_patch() computes from the cursor radius, so the mesh subdivides more finely
    // at the boundary of a stroke (less staircase look). 1.f = stock behavior. Forces
    // select_patch() to recompute edge_limit on its next call regardless of cursor radius.
    void set_precision_factor(float factor);

    // Create new object on a TriangleMesh. The referenced mesh must
    // stay valid, a ptr to it is saved and used.
    explicit TriangleSelector(const TriangleMesh& mesh, float edge_limit = 0.6f);

    // Returns the facet_idx of the unsplit triangle containing the "hit". Returns -1 if the triangle isn't found.
    [[nodiscard]] int select_unsplit_triangle(const Vec3f &hit, int facet_idx) const;
    [[nodiscard]] int select_unsplit_triangle(const Vec3f &hit, int facet_idx, const Vec3i32 &neighbors) const;

    // NEOTKO_COLORSTITCH_TAG — s118 (eyedropper) / s130 port: estado (slot/EBT) del
    // triángulo sin-dividir bajo un hit. Devuelve NONE si no se resuelve el triángulo.
    [[nodiscard]] EnforcerBlockerType get_state_at(const Vec3f &hit, int facet_idx) const {
        const int leaf = select_unsplit_triangle(hit, facet_idx);
        return (leaf >= 0 && leaf < (int)m_triangles.size())
                   ? m_triangles[leaf].get_state() : EnforcerBlockerType::NONE;
    }

    // NEOTKO_PAINTCARRY_TAG_START — carry painting over to another mesh (booleans).
    // State of the leaf under `pt` (mesh coords, on or very near facet `facet_idx` of the
    // original mesh). Walks down the split tree to the child that best contains the point, so
    // points on an edge between two children still resolve. `leaf_area` gets the area of that
    // leaf (mesh coords): small leaves only exist near the border of a stroke.
    [[nodiscard]] EnforcerBlockerType leaf_state_at(int facet_idx, const Vec3f &pt, float *leaf_area = nullptr) const;

    struct SampledState {
        EnforcerBlockerType state     = EnforcerBlockerType::NONE;
        // Area of the painted piece the sample fell in (mesh coords of this selector), 0 = no
        // limit. A triangle bigger than that could hide a stroke between its samples, so it is
        // split until it is not.
        float               leaf_area = 0.f;
    };
    // Repaint the whole mesh from a function that gives the state at any point (mesh coords).
    // Each triangle is sampled at its corners, edge midpoints and centre; where the samples
    // disagree, or the triangle is bigger than the painting it sits on, it is split (down to
    // `edge_limit`) and sampled again. Facets flagged in `skip` are left unpainted and unsampled
    // (their painting is copied in by the caller).
    void resample(const std::function<SampledState(const Vec3f &)> &sampler, float edge_limit, const std::vector<bool> *skip = nullptr);
    // The same, the sampler also told the facet of the mesh the point is asked for: on an edge between two faces the point
    // alone cannot say which of the two colours is meant.
    void resample_facets(const std::function<SampledState(const Vec3f &, int)> &sampler, float edge_limit, const std::vector<bool> *skip = nullptr);
    // NEOTKO_PAINTCARRY_TAG_END

    // Select all triangles fully inside the circle, subdivide where needed.
    void select_patch(int                       facet_start,                   // facet of the original mesh (unsplit) that the hit point belongs to
                      std::unique_ptr<Cursor> &&cursor,                        // Cursor containing information about the point where to start, camera position (mesh coords), matrix to get from mesh to world, and its shape and type.
                      EnforcerBlockerType       new_state,                     // enforcer or blocker?
                      const Transform3d        &trafo_no_translate,            // matrix to get from mesh to world without translation
                      bool                      triangle_splitting,            // If triangles will be split base on the cursor or not
                      float                     highlight_by_angle_deg = 0.f); // The maximal angle of overhang. If it is set to a non-zero value, it is possible to paint only the triangles of overhang defined by this angle in degrees.

    void seed_fill_select_triangles(const Vec3f        &hit,                          // point where to start
                                    int                 facet_start,                  // facet of the original mesh (unsplit) that the hit point belongs to
                                    const Transform3d  &trafo_no_translate,           // matrix to get from mesh to world without translation
                                    const ClippingPlane &clp,                         // Clipping plane to limit painting to not clipped facets only
                                    float               seed_fill_angle,              // the maximal angle between two facets to be painted by the same color
                                    float               highlight_by_angle_deg = 0.f, // The maximal angle of overhang. If it is set to a non-zero value, it is possible to paint only the triangles of overhang defined by this angle in degrees.
                                    bool                force_reselection = false);   // force reselection of the triangle mesh even in cases that mouse is pointing on the selected triangle

    void bucket_fill_select_triangles(const Vec3f         &hit,                        // point where to start
                                      int                  facet_start,                // facet of the original mesh (unsplit) that the hit point belongs to
                                      const ClippingPlane &clp,                        // Clipping plane to limit painting to not clipped facets only
                                      float                seed_fill_angle,            // BBS: the maximal angle between two facets to be painted by the same color
                                      bool                 propagate,                  // if bucket fill is propagated to neighbor faces or if it fills the only facet of the modified mesh that the hit point belongs to.
                                      bool                 force_reselection = false); // force reselection of the triangle mesh even in cases that mouse is pointing on the selected triangle

    // NEOTKO_COLORSTITCH_TAG — reset to NONE every painted leaf triangle whose source
    // facet does not face up (world +Z) within the given cutoff. ColorStitch is a
    // top-surface effect, so the painter calls this after each stroke to keep paint
    // off side/bottom walls. `min_world_normal_z` is the cosine cutoff on the world
    // normal's Z (e.g. 0.30 ≈ keep faces within ~72° of vertical). `trafo_no_translate`
    // maps mesh→world (only its 3×3 is used). Returns the number of leaves cleared.
    int                  discard_non_top_facing(const Transform3d &trafo_no_translate, float min_world_normal_z);

    // NEOTKO_BOTTOM_TAG — Fase 1 (§4.0): zone-aware variant of the discard above.
    // Each painted leaf belongs to a slot (== its EnforcerBlockerType state). For that
    // slot the caller declares which surface zone(s) its profile targets:
    //   slot_wants_top[state]    → keep the leaf if it faces UP   (world normal_z >= +cutoff)
    //   slot_wants_bottom[state] → keep the leaf if it faces DOWN (world normal_z <= -cutoff)
    // A profile may target both (keeps up- and down-facing, discards laterals); one that
    // targets neither (or a state out of range) falls back to the legacy top-only rule.
    // Laterals (|normal_z| < cutoff) are always discarded — this preserves the s145
    // anti-bleed guarantee while letting the Bottom WIP zone retain the underside.
    // Returns the number of leaves cleared.
    int                  discard_non_zone_facing(const Transform3d &trafo_no_translate, float cutoff,
                                                 const std::vector<bool> &slot_wants_top,
                                                 const std::vector<bool> &slot_wants_bottom);

    bool                 has_facets(EnforcerBlockerType state) const;
    static bool          has_facets(const TriangleSplittingData &data, EnforcerBlockerType test_state);
    int                  num_facets(EnforcerBlockerType state) const;
    // Get facets at a given state. Don't triangulate T-joints.
    indexed_triangle_set get_facets(EnforcerBlockerType state) const;
    // NEOTKO_COLORSTITCH_TAG — like get_facets(state), but also fills `src_facets` with the
    // originating triangle index (into m_triangles) for each emitted triangle, parallel to
    // the returned indices. Lets callers map connected components (islands) back to facets.
    indexed_triangle_set get_facets(EnforcerBlockerType state, std::vector<int>& src_facets) const;
    // NEOTKO_PROFILE_TAG — s235 F5a: área pintada (cualquier estado != NONE) agrupada por
    // FACETA ORIGINAL de la malla sin dividir. `out` se redimensiona al número de facetas
    // originales. Es la única forma barata de comparar DOS selectores distintos (MMU y
    // ColorStitch) sobre la misma malla: sus índices de m_triangles NO son comparables entre
    // sí porque cada uno subdivide donde le da la gana, pero `source_triangle` sí lo es.
    void painted_area_per_source_facet(std::vector<float>& out) const;
    // Get facets at a given state. Triangulate T-joints.
    indexed_triangle_set get_facets_strict(EnforcerBlockerType state) const;
    // Get edges around the selected area by seed fill.
    std::vector<Vec2i32> get_seed_fill_contour() const;

    // BBS
    void get_facets(std::vector<indexed_triangle_set>& facets_per_type) const;

    // Set facet of the mesh to a given state. Only works for original triangles.
    void set_facet(int facet_idx, EnforcerBlockerType state);

    // Clear everything and make the tree empty.
    void reset();

    // Remove all unnecessary data.
    void garbage_collect();

    // Orca: remap the state of triangles according to the state_map
    void remap_triangle_state(const EnforcerBlockerStateMap& state_map);


    // Store the division trees in compact form (a long stream of bits for each triangle of the original mesh).
    // First vector contains pairs of (triangle index, first bit in the second vector).
    TriangleSplittingData serialize() const;

    // Load serialized data. Assumes that correct mesh is loaded.
    void deserialize(const TriangleSplittingData& data,
                     bool                                                                  needs_reset = true,
                     EnforcerBlockerType                                                   max_ebt     = EnforcerBlockerType::ExtruderMax,
                     EnforcerBlockerType                                                   to_delete_filament = EnforcerBlockerType::NONE,
                     EnforcerBlockerType                                                   replace_filament   = EnforcerBlockerType::NONE,
                     const EnforcerBlockerStateMap                                        *state_map         = nullptr);

    // Extract all used facet states from the given TriangleSplittingData.
    static std::vector<EnforcerBlockerType> extract_used_facet_states(const TriangleSplittingData &data);

    // For all triangles, remove the flag indicating that the triangle was selected by seed fill.
    void seed_fill_unselect_all_triangles();

    // For all triangles selected by seed fill, set new EnforcerBlockerType and remove flag indicating that triangle was selected by seed fill.
    // The operation may merge split triangles if they are being assigned the same color.
    void seed_fill_apply_on_triangles(EnforcerBlockerType new_state);

protected:
    // Triangle and info about how it's split.
    class Triangle {
    public:
        // Use TriangleSelector::push_triangle to create a new triangle.
        // It increments/decrements reference counter on vertices.
        Triangle(int a, int b, int c, int source_triangle, const EnforcerBlockerType init_state)
            : verts_idxs{a, b, c},
              source_triangle{source_triangle},
              state{init_state}
        {
            // Initialize bit fields. Default member initializers are not supported by C++17.
            m_selected_by_seed_fill = false;
            m_valid = true;
        }
        // Indices into m_vertices.
        std::array<int, 3> verts_idxs;

        // Index of the source triangle at the initial (unsplit) mesh.
        int source_triangle;

        // Children triangles.
        std::array<int, 4> children;

        // Set the division type.
        void set_division(int sides_to_split, int special_side_idx);

        // Get/set current state.
        void set_state(EnforcerBlockerType type) { assert(!is_split()); state = type; }
        EnforcerBlockerType get_state() const { assert(! is_split()); return state; }

        // Set if the triangle has been selected or unselected by seed fill.
        void select_by_seed_fill() { assert(! is_split()); m_selected_by_seed_fill = true; }
        void unselect_by_seed_fill() { assert(! is_split()); m_selected_by_seed_fill = false; }
        // Get if the triangle has been selected or not by seed fill.
        bool is_selected_by_seed_fill() const { assert(! is_split()); return m_selected_by_seed_fill; }

        // Is this triangle valid or marked to be removed?
        bool valid() const noexcept { return m_valid; }
        // Get info on how it's split.
        bool is_split() const noexcept { return number_of_split_sides() != 0; }
        int number_of_split_sides() const noexcept { return number_of_splits; }
        int special_side() const noexcept { assert(is_split()); return special_side_idx; }

    private:
        friend TriangleSelector;

        // Packing the rest of member variables into 4 bytes, aligned to 4 bytes boundary.
        char number_of_splits { 0 };
        // Index of a vertex opposite to the split edge (for number_of_splits == 1)
        // or index of a vertex shared by the two split edges (for number_of_splits == 2).
        // For number_of_splits == 3, special_side_idx is always zero.
        char special_side_idx { 0 };
        bool m_selected_by_seed_fill : 1;
        // Is this triangle valid or marked to be removed?
        bool m_valid : 1;

        // Orca:
        // IMPORTANT: `state` is intentionally placed after all other small members
        // to prevent compilers from packing it in a way that would create
        // data races during parallel processing. A write to `state` could
        // otherwise become a non-atomic read-modify-write on a memory word
        // that also contains other (bit-field) members, causing race conditions.
        EnforcerBlockerType state;
    };

    struct Vertex {
        explicit Vertex(const stl_vertex& vert)
            : v{vert},
              ref_cnt{0}
        {}
        stl_vertex v;
        int ref_cnt;
    };

    void append_touching_subtriangles(int itriangle, int vertexi, int vertexj, std::vector<int>& touching_subtriangles_out) const;
    bool verify_triangle_neighbors(const Triangle& tr, const Vec3i32& neighbors) const;


    // Lists of vertices and triangles, both original and new
    std::vector<Vertex> m_vertices;
    std::vector<Triangle> m_triangles;
    const TriangleMesh &m_mesh;
    const std::vector<Vec3i32> m_neighbors;
    const std::vector<Vec3f> m_face_normals;

    // BBS
    float m_edge_limit = 0.6f;

    // NEOTKO_PAINTERPRO_TAG — see set_precision_factor(). 1.f = stock behavior.
    float m_precision_factor = 1.f;

    // Number of invalid triangles (to trigger garbage collection).
    int m_invalid_triangles;

    // Limiting length of triangle side (squared).
    float m_edge_limit_sqr = 1.f;

    // Number of original vertices and triangles.
    int m_orig_size_vertices = 0;
    int m_orig_size_indices = 0;

    std::unique_ptr<Cursor> m_cursor;
    // Zero indicates an uninitialized state.
    float m_old_cursor_radius_sqr = 0;

    // Private functions:
private:
    bool select_triangle(int facet_idx, EnforcerBlockerType type, bool triangle_splitting);
    bool select_triangle_recursive(int facet_idx, const Vec3i32 &neighbors, EnforcerBlockerType type, bool triangle_splitting);
    void undivide_triangle(int facet_idx);
    void split_triangle(int facet_idx, const Vec3i32 &neighbors);
    void remove_useless_children(int facet_idx); // No hidden meaning. Triangles are meant.
    void apply_resample_plan(int facet_idx, const Vec3i32 &neighbors, const std::vector<int16_t> &plan, size_t &pos); // NEOTKO_PAINTCARRY_TAG
    bool is_facet_clipped(int facet_idx, const ClippingPlane &clp) const;
    int  push_triangle(int a, int b, int c, int source_triangle, EnforcerBlockerType state = EnforcerBlockerType{0});
    void perform_split(int facet_idx, const Vec3i32 &neighbors, EnforcerBlockerType old_state);
    Vec3i32 child_neighbors(const Triangle &tr, const Vec3i32 &neighbors, int child_idx) const;
    Vec3i32 child_neighbors_propagated(const Triangle &tr, const Vec3i32 &neighbors_propagated, int child_idx, const Vec3i32 &child_neighbors) const;
    // Return child of itriangle at a CCW oriented side (vertexi, vertexj), either first or 2nd part.
    // If itriangle == -1 or if the side sharing (vertexi, vertexj) is not split, return -1.
    enum class Partition {
        First,
        Second,
    };
    int neighbor_child(const Triangle& tr, int vertexi, int vertexj, Partition partition) const;
    int neighbor_child(int itriangle, int vertexi, int vertexj, Partition partition) const;
    int triangle_midpoint(const Triangle& tr, int vertexi, int vertexj) const;
    int triangle_midpoint(int itriangle, int vertexi, int vertexj) const;
    int triangle_midpoint_or_allocate(int itriangle, int vertexi, int vertexj);

    static std::pair<int, int> triangle_subtriangles(const Triangle &tr, int vertexi, int vertexj);
    std::pair<int, int>        triangle_subtriangles(int itriangle, int vertexi, int vertexj) const;

    //void append_touching_subtriangles(int itriangle, int vertexi, int vertexj, std::vector<int> &touching_subtriangles_out) const;
    void append_touching_edges(int itriangle, int vertexi, int vertexj, std::vector<Vec2i32> &touching_edges_out) const;

#ifndef NDEBUG
    //bool verify_triangle_neighbors(const Triangle& tr, const Vec3i32& neighbors) const;
    bool verify_triangle_midpoints(const Triangle& tr) const;
#endif // NDEBUG

    void get_facets_strict_recursive(
        const Triangle                              &tr,
        const Vec3i32                                 &neighbors,
        EnforcerBlockerType                          state,
        std::vector<stl_triangle_vertex_indices>    &out_triangles) const;
    void get_facets_split_by_tjoints(const Vec3i32 &vertices, const Vec3i32 &neighbors, std::vector<stl_triangle_vertex_indices> &out_triangles) const;

    void get_seed_fill_contour_recursive(int facet_idx, const Vec3i32 &neighbors, const Vec3i32 &neighbors_propagated, std::vector<Vec2i32> &edges_out) const;

    int m_free_triangles_head { -1 };
    int m_free_vertices_head { -1 };
};




} // namespace Slic3r

#endif // libslic3r_TriangleSelector_hpp_
