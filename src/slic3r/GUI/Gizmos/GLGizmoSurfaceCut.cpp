// NEOTKO_SURFACECUT_TAG (22-dic-2026) — see GLGizmoSurfaceCut.hpp and docs/WIP/SURFACE_CUT.md.
#include "GLGizmoSurfaceCut.hpp"
#include "GizmoNeotkoStyle.hpp"
#include "GLGizmosCommon.hpp"

#include "libslic3r/AABBMesh.hpp"
#include "libslic3r/Model.hpp"
#include "slic3r/GUI/3DScene.hpp"
#include "slic3r/GUI/Camera.hpp"
#include "slic3r/GUI/GLCanvas3D.hpp"
#include "slic3r/GUI/GLShader.hpp"
#include "slic3r/GUI/GUI_App.hpp"
#include "slic3r/GUI/I18N.hpp"
#include "slic3r/GUI/ImGuiWrapper.hpp"
#include "slic3r/GUI/MsgDialog.hpp"
#include "slic3r/GUI/PartPlate.hpp"
#include "slic3r/GUI/Plater.hpp"
#include "slic3r/GUI/Selection.hpp"
#include "slic3r/GUI/format.hpp"

#include <GL/glew.h>
#include <imgui/imgui.h>
#include <wx/utils.h>

#include <algorithm>
#include <chrono>
#include <cmath>

namespace Slic3r {
namespace GUI {

using namespace NeoCut;

namespace {
Vec3d v3(const std::array<double, 3>& a) { return Vec3d(a[0], a[1], a[2]); }
void  put(std::array<double, 3>& a, const Vec3d& v) { a = { v.x(), v.y(), v.z() }; }

// The pieces in rows, around where the object was and inside the plate: one long row went off the bed (dragon, 22-dic-2026).
void lay_in_rows(const ModelObjectPtrs& objects, size_t inst, const Vec3d& centre, const BoundingBoxf3& plate)
{
    const double gap = 5., margin = 4.;
    std::vector<BoundingBoxf3> box;
    double widest = 0.;
    for (const ModelObject* o : objects) {
        box.push_back(o->instance_bounding_box(std::min(inst, o->instances.size() - 1)));
        widest = std::max(widest, box.back().size().x());
    }
    const Vec2d  room(plate.size().x() - 2. * margin, plate.size().y() - 2. * margin);
    // As square as the pieces allow, and never wider than the plate.
    double area = 0.;
    for (const BoundingBoxf3& b : box)
        area += (b.size().x() + gap) * (b.size().y() + gap);
    const double limit = std::max(widest, std::min(room.x(), 1.3 * std::sqrt(area)));
    std::vector<Vec2d> at(box.size());   // lower left corner of each one, from the corner of the group
    double x = 0., y = 0., row = 0., w = 0.;
    for (size_t i = 0; i < box.size(); ++i) {
        const Vec3d s = box[i].size();
        if (x > 0. && x + s.x() > limit) { x = 0.; y += row + gap; row = 0.; }
        at[i] = Vec2d(x, y);
        x += s.x() + gap;
        w   = std::max(w, x - gap);
        row = std::max(row, s.y());
    }
    const Vec2d size(w, y + row), lo(plate.min.x() + margin, plate.min.y() + margin), hi(plate.max.x() - margin, plate.max.y() - margin);
    Vec2d       corner = Vec2d(centre.x(), centre.y()) - 0.5 * size;
    for (int k = 0; k < 2; ++k)
        corner(k) = size(k) > hi(k) - lo(k) ? 0.5 * (lo(k) + hi(k) - size(k)) : std::clamp(corner(k), lo(k), hi(k) - size(k));
    for (size_t i = 0; i < box.size(); ++i) {
        const Vec3d d(corner.x() + at[i].x() - box[i].min.x(), corner.y() + at[i].y() - box[i].min.y(), 0.);
        for (ModelInstance* n : objects[i]->instances)
            n->set_offset(n->get_offset() + d);
        objects[i]->invalidate_bounding_box();
    }
}
constexpr double GrabPx = 9.;   // how near a point or a connector the click has to be
constexpr double LinePx = 6.;
Vec3d bezier(const PaintSurfaceClick& A, const PaintSurfaceClick& B, double t)
{
    const double u = 1. - t;
    return u * u * u * v3(A.p) + 3. * u * u * t * Vec3d(v3(A.p) + v3(A.out)) + 3. * u * t * t * Vec3d(v3(B.p) + v3(B.in)) + t * t * t * v3(B.p);
}
Vec3d natural_handle(const PaintSurfacePath& path, size_t i)   // what smooth_handles() gives this point
{
    const size_t n = path.clicks.size();
    if (n < 3 || (!path.closed && (i == 0 || i + 1 == n)))
        return Vec3d::Zero();
    return (v3(path.clicks[(i + 1) % n].p) - v3(path.clicks[(i + n - 1) % n].p)) / 6.;
}
} // namespace

GLGizmoSurfaceCut::GLGizmoSurfaceCut(GLCanvas3D& parent, const std::string& icon_filename, unsigned int sprite_id)
    : GLGizmoBase(parent, icon_filename, sprite_id)
{}

bool GLGizmoSurfaceCut::on_init()
{
    m_shortcut_key = 0;
    return true;
}
std::string GLGizmoSurfaceCut::on_get_name() const { return _u8L("Surface Cut"); }

bool GLGizmoSurfaceCut::on_is_activable() const
{
    const Selection& sel = m_parent.get_selection();
    return m_parent.get_canvas_type() == GLCanvas3D::ECanvasType::CanvasView3D && sel.is_single_full_instance() && !sel.is_wipe_tower();
}
CommonGizmosDataID GLGizmoSurfaceCut::on_get_requirements() const { return CommonGizmosDataID::SelectionInfo; }

void GLGizmoSurfaceCut::on_set_state()
{
    if (get_state() == Off) {
        if (m_object_id.valid())
            m_sessions[m_object_id] = m_s;
        m_object_id  = ObjectID();
        m_source.reset();
        m_source_key = 0;
        m_mode       = Mode::Edit;
        m_drawing    = PaintSurfacePath();
        m_drag       = Drag::None;
        m_undo.clear();
        ++m_wanted;   // what is still being worked out is not for us any more
        m_preview    = Preview();
        m_message.clear();
        m_lines.clear();
        m_caps.reset();
        m_caps_bad.reset();
        m_pins.reset();
    }
}

void GLGizmoSurfaceCut::data_changed(bool)
{
    // refresh() looks the object up again every frame and never keeps a pointer to the model.
    m_parent.set_as_dirty();
}

// =====================================================================================================================
// Object
// =====================================================================================================================
const ModelObject* GLGizmoSurfaceCut::object() const
{
    const Selection& sel = m_parent.get_selection();
    const int        oi  = sel.get_object_idx();
    const Model&     m   = wxGetApp().plater()->model();
    return oi >= 0 && oi < int(m.objects.size()) ? m.objects[size_t(oi)] : nullptr;
}
const ModelInstance* GLGizmoSurfaceCut::instance() const
{
    const ModelObject* o = object();
    const int          i = m_parent.get_selection().get_instance_idx();
    return o != nullptr && i >= 0 && i < int(o->instances.size()) ? o->instances[size_t(i)] : nullptr;
}
Transform3d GLGizmoSurfaceCut::to_world() const
{
    const ModelInstance* i = instance();
    return i != nullptr ? i->get_transformation().get_matrix() : Transform3d::Identity();
}

bool GLGizmoSurfaceCut::refresh()
{
    const ModelObject*   o = object();
    const ModelInstance* i = instance();
    if (o == nullptr || i == nullptr)
        return false;
    if (o->id() != m_object_id) {
        if (m_object_id.valid())
            m_sessions[m_object_id] = m_s;
        const auto it = m_sessions.find(o->id());
        const Joint joint = m_s.joint;   // the settings go from one object to the next
        m_s = it != m_sessions.end() ? it->second : State();
        if (it == m_sessions.end())
            m_s.joint = joint;
        m_object_id  = o->id();
        m_source_key = 0;
        m_undo.clear();
        m_mode    = Mode::Edit;
        m_drawing = PaintSurfacePath();
        m_drag    = Drag::None;
        m_message.clear();
    }
    size_t key = 1469598103934665603ull;
    auto   mix = [&key](size_t v) { key = (key ^ v) * 1099511628211ull; };
    auto   mix_d = [&mix](const Transform3d& t) { for (int k = 0; k < 16; ++k) mix(std::hash<double>()(std::round(t.matrix().data()[k] * 1e7))); };
    for (const ModelVolume* v : o->volumes)
        if (v->is_model_part()) {
            mix(size_t(v->id().id));
            mix(v->mesh().its.indices.size());
            mix(size_t(v->get_mesh_shared_ptr().get()));
            mix_d(v->get_matrix());
        }
    Transform3d t = i->get_matrix_no_offset();
    mix_d(t);
    if (key != m_source_key || m_source == nullptr) {
        wxBusyCursor wait;
        m_source     = std::make_shared<const Source>(*o, size_t(m_parent.get_selection().get_instance_idx()));
        m_source_key = key;
        changed();
    }
    return !m_source->empty();
}

// =====================================================================================================================
// Picking, in the object frame
// =====================================================================================================================
bool GLGizmoSurfaceCut::ray(const Vec2d& mouse, Vec3d& from, Vec3d& dir) const
{
    const Camera&             camera = wxGetApp().plater()->get_camera();
    const Matrix4d            inv    = Matrix4d(camera.get_projection_matrix().matrix() * camera.get_view_matrix().matrix()).inverse();
    const std::array<int, 4>& vp     = camera.get_viewport();
    const double nx = 2. * (mouse.x() - vp[0]) / double(vp[2]) - 1., ny = 1. - 2. * (mouse.y() + vp[1]) / double(vp[3]);
    const Vec4d  A = inv * Vec4d(nx, ny, -1., 1.), B = inv * Vec4d(nx, ny, 1., 1.);
    if (std::abs(A.w()) < 1e-12 || std::abs(B.w()) < 1e-12)
        return false;
    const Transform3d back = to_world().inverse();
    from = back * Vec3d(A.head<3>() / A.w());
    dir  = back * Vec3d(B.head<3>() / B.w()) - from;
    if (dir.squaredNorm() < 1e-20)
        return false;
    dir.normalize();
    return true;
}
bool GLGizmoSurfaceCut::pick(const Vec2d& mouse, Vec3d& p, Vec3d& n) const
{
    Vec3d a, d;
    if (m_source == nullptr || m_source->empty() || !ray(mouse, a, d))
        return false;
    const AABBMesh::hit_result h = m_source->aabb().query_ray_hit(a, d);
    if (!h.is_hit())
        return false;
    p = h.position();
    n = h.normal().normalized();
    if (n.dot(d) > 0.)
        n = -n;
    return -n.dot(d) >= 0.1;   // on the silhouette the hit may land on the face behind
}
bool GLGizmoSurfaceCut::screen(const Vec3d& p, Vec2d& px) const
{
    const Camera& camera = wxGetApp().plater()->get_camera();
    const Vec3d   w      = to_world() * p;
    const Vec4d   c      = camera.get_projection_matrix().matrix() * camera.get_view_matrix().matrix() * Vec4d(w.x(), w.y(), w.z(), 1.);
    if (c.w() <= 1e-12)
        return false;
    const std::array<int, 4>& vp = camera.get_viewport();
    px = Vec2d((c.x() / c.w() + 1.) * 0.5 * vp[2] + vp[0], (1. - c.y() / c.w()) * 0.5 * vp[3] - vp[1]);
    return true;
}
bool GLGizmoSurfaceCut::visible(const Vec3d& p) const
{
    Vec2d px;
    Vec3d a, d;
    if (m_source == nullptr || m_source->empty() || !screen(p, px) || !ray(px, a, d))
        return true;
    const AABBMesh::hit_result h = m_source->aabb().query_ray_hit(a, d);
    return !h.is_hit() || (m_source->to_mm().linear() * Vec3d(h.position() - p)).norm() < 0.8;
}
bool GLGizmoSurfaceCut::pick_cap(const Vec2d& mouse, int curve, Vec3d& p, int& hit_curve) const
{
    Vec3d a, d;
    if (!ray(mouse, a, d))
        return false;
    double best = 1e300;
    size_t f    = 0;
    for (size_t c = 0; c < m_preview.cap_facets.size(); ++c)
        for (int k = 0; k < m_preview.cap_facets[c] && f < m_preview.caps.indices.size(); ++k, ++f) {
            if (curve >= 0 && curve != int(c))
                continue;
            const stl_triangle_vertex_indices& t = m_preview.caps.indices[f];
            const Vec3d v0 = m_preview.caps.vertices[t[0]].cast<double>(), e1 = m_preview.caps.vertices[t[1]].cast<double>() - v0,
                        e2 = m_preview.caps.vertices[t[2]].cast<double>() - v0, h = d.cross(e2);
            const double det = e1.dot(h);
            if (std::abs(det) < 1e-14)
                continue;
            const Vec3d  s = a - v0;
            const double u = s.dot(h) / det;
            if (u < 0. || u > 1.)
                continue;
            const Vec3d  q = s.cross(e1);
            const double v = d.dot(q) / det, l = e2.dot(q) / det;
            if (v < 0. || u + v > 1. || l <= 0. || l >= best)
                continue;
            best      = l;
            hit_curve = int(c);
        }
    p = a + d * best;
    return best < 1e300;
}
int GLGizmoSurfaceCut::pick_line(const Vec2d& mouse, int curve, double& dist) const
{
    if (curve < 0 || curve >= int(m_s.curves.size()))
        return -1;
    const std::vector<PaintSurfaceClick>& ks = m_s.curves[size_t(curve)].path.clicks;
    int seg = -1;
    for (size_t i = 0; i < ks.size(); ++i) {
        Vec2d prev;
        bool  has = false;
        for (int j = 0; j <= 12; ++j) {
            Vec2d q;
            if (!screen(bezier(ks[i], ks[(i + 1) % ks.size()], j / 12.), q)) {
                has = false;
                continue;
            }
            if (has) {
                const Vec2d  d  = q - prev;
                const double l2 = d.squaredNorm(), t = l2 > 1e-12 ? std::clamp((mouse - prev).dot(d) / l2, 0., 1.) : 0.;
                const double r  = (prev + d * t - mouse).norm();
                if (r < dist) { dist = r; seg = int(i); }
            }
            prev = q;
            has  = true;
        }
    }
    return seg;
}

// =====================================================================================================================
// Edits
// =====================================================================================================================
void GLGizmoSurfaceCut::remember()
{
    m_undo.push_back(m_s);
    if (m_undo.size() > 100)
        m_undo.erase(m_undo.begin());
}
void GLGizmoSurfaceCut::changed()
{
    ++m_wanted;
    m_lines_dirty = true;
    m_parent.set_as_dirty();
}
bool GLGizmoSurfaceCut::local_undo()
{
    if (m_drag != Drag::None)
        return true;
    if (m_mode == Mode::Draw && !m_drawing.clicks.empty()) {
        m_drawing.clicks.pop_back();
        changed();
        return true;
    }
    if (m_undo.empty())
        return false;
    m_s = std::move(m_undo.back());
    m_undo.pop_back();
    m_message.clear();
    changed();
    return true;
}
bool GLGizmoSurfaceCut::on_key_code(int key)
{
    if (key == WXK_ESCAPE && (m_mode != Mode::Edit || m_drag != Drag::None)) {   // leaves the tool, not the gizmo
        m_drag = Drag::None;
        if (m_mode == Mode::Draw && !m_drawing.clicks.empty()) {
            m_drawing.clicks.pop_back();
            changed();
        } else
            set_mode(Mode::Edit);
        return true;
    }
    if ((key == WXK_RETURN || key == WXK_NUMPAD_ENTER) && m_mode == Mode::Draw) {
        close_drawing();
        return true;
    }
    if ((key == WXK_DELETE || key == WXK_BACK) && m_mode == Mode::Edit && m_s.selected >= 0 && m_s.selected < int(m_s.curves.size())) {
        remove_curve(m_s.selected);
        return true;
    }
    return false;
}
void GLGizmoSurfaceCut::set_mode(Mode m)
{
    m_mode    = m;
    m_drawing = PaintSurfacePath();
    m_message.clear();
    changed();
}
void GLGizmoSurfaceCut::remove_curve(int i)
{
    if (i < 0 || i >= int(m_s.curves.size()))
        return;
    remember();
    m_s.curves.erase(m_s.curves.begin() + i);
    m_s.selected = std::min(m_s.selected, int(m_s.curves.size()) - 1);
    changed();
}
void GLGizmoSurfaceCut::add_ring(const Vec2d& a, const Vec2d& b)
{
    // The first thing the line meets, from its middle out.
    Vec3d hit, n;
    bool  found = false;
    for (double t : { 0.5, 0.4, 0.6, 0.3, 0.7, 0.2, 0.8, 0.1, 0.9 })
        if (pick(a + (b - a) * t, hit, n)) { found = true; break; }
    if (!found) {
        m_message = _u8L("The line does not cross the object.");
        return;
    }
    Vec3d a0, da, b0, db;
    if (!ray(a, a0, da) || !ray(b, b0, db))
        return;
    // The plane through the eye and the line. In parallel view both rays are the same way: the line itself is the other side.
    const Vec3d plane = da.cross(Vec3d(b0 + db * 1000. - a0));
    if (plane.norm() < 1e-9) {
        m_message = _u8L("Drag a longer line.");
        return;
    }
    std::string error;
    Curve       c;
    c.path = m_source->ring(a0, plane.normalized(), hit, error);
    if (c.path.clicks.size() < 3) {
        m_message = _u8L(error);
        return;
    }
    remember();
    m_s.curves.push_back(std::move(c));
    m_s.selected = int(m_s.curves.size()) - 1;
    m_mode       = Mode::Edit;
    m_message.clear();
    changed();
}
void GLGizmoSurfaceCut::close_drawing()
{
    if (m_drawing.clicks.size() < 3) {
        m_message = _u8L("A closed curve needs three points at least.");
        return;
    }
    remember();
    Curve c;
    c.path        = m_drawing;
    c.path.closed = true;
    m_s.curves.push_back(std::move(c));
    m_s.selected = int(m_s.curves.size()) - 1;
    m_mode       = Mode::Edit;
    m_drawing    = PaintSurfacePath();
    m_message.clear();
    changed();
}
bool GLGizmoSurfaceCut::auto_handle(const PaintSurfacePath& path, size_t i)
{
    const Vec3d h = natural_handle(path, i);
    return h.norm() > 1e-9 && (v3(path.clicks[i].out) - h).norm() < 1e-6 + 1e-4 * h.norm();
}
std::vector<Vec3d> GLGizmoSurfaceCut::sites_of(int curve) const
{
    if (curve < 0 || curve >= int(m_s.curves.size()))
        return {};
    if (m_s.curves[size_t(curve)].by_hand)
        return m_s.curves[size_t(curve)].sites;
    std::vector<Vec3d> out;
    if (m_shown == m_wanted)
        for (const Site& s : m_preview.sites)
            if (s.curve == curve && s.fits)
                out.push_back(s.p);
    return out;
}
void GLGizmoSurfaceCut::set_sites(int curve, std::vector<Vec3d> sites)
{
    remember();
    m_s.curves[size_t(curve)].by_hand = true;
    m_s.curves[size_t(curve)].sites   = std::move(sites);
    m_s.selected = curve;
    changed();
}

// =====================================================================================================================
// Mouse
// =====================================================================================================================
bool GLGizmoSurfaceCut::on_mouse(const wxMouseEvent& evt)
{
    if (m_drag == Drag::None && !evt.LeftDown())
        return false;   // the camera and everything else keep working
    if (!refresh()) {
        m_drag = Drag::None;
        return false;
    }
    const Vec2d mouse(evt.GetX(), evt.GetY());

    // ---- a drag of ours ----
    if (m_drag != Drag::None && !evt.LeftDown()) {
        const bool up = evt.LeftUp() || (!evt.LeftIsDown() && !evt.Dragging());   // also a LeftUp lost outside the window
        if (evt.Dragging() && evt.LeftIsDown()) {
            m_drag_to = mouse;
            const bool moved = m_drag_moved || (mouse - m_drag_from).norm() > 4.;
            Vec3d p, n;
            switch (m_drag) {
            case Drag::Pull:   // pulls a curve out of the point just placed
                if (moved && !m_drawing.clicks.empty()) {
                    PaintSurfaceClick& k  = m_drawing.clicks.back();
                    const Vec3d        kn = v3(k.n);
                    Vec3d              a, d;
                    if (ray(mouse, a, d) && std::abs(d.dot(kn)) > 1e-3) {
                        const Vec3d h = a + d * ((v3(k.p) - a).dot(kn) / d.dot(kn)) - v3(k.p);
                        put(k.out, h);
                        put(k.in, Vec3d(-h));
                        changed();
                    }
                }
                break;
            case Drag::Point:
                if (moved && m_s.selected >= 0 && pick(mouse, p, n)) {
                    if (!m_drag_moved)
                        remember();
                    PaintSurfacePath&  path = m_s.curves[size_t(m_s.selected)].path;
                    const size_t       c = path.clicks.size(), i = size_t(m_drag_i);
                    const size_t       near_i[3] = { (i + c - 1) % c, i, (i + 1) % c };
                    bool               smooth[3];
                    for (int k = 0; k < 3; ++k)
                        smooth[k] = auto_handle(path, near_i[k]);
                    put(path.clicks[i].p, p);
                    put(path.clicks[i].n, n);
                    for (int k = 0; k < 3; ++k)
                        if (smooth[k]) {
                            const Vec3d h = natural_handle(path, near_i[k]);
                            put(path.clicks[near_i[k]].out, h);
                            put(path.clicks[near_i[k]].in, Vec3d(-h));
                        }
                    changed();
                }
                break;
            case Drag::Site:
                if (int c = -1; moved && pick_cap(mouse, m_s.selected, p, c)) {
                    m_drag_sites[size_t(m_drag_i)] = p;
                    m_parent.set_as_dirty();
                }
                break;
            default: break;
            }
            m_drag_moved = moved;
            m_parent.set_as_dirty();
            return true;
        }
        if (up) {
            const Drag was = m_drag;
            m_drag = Drag::None;
            if (was == Drag::Ring) {
                if ((mouse - m_drag_from).norm() > 8.)
                    add_ring(m_drag_from, mouse);
                else
                    m_message = _u8L("Drag a line across the object, where you want the cut.");
            } else if (was == Drag::Site && m_drag_moved)
                set_sites(m_s.selected, m_drag_sites);
            else if (was == Drag::Point && m_drag_moved)
                changed();   // the preview waits for the end of the drag
            m_drag_moved = false;
            m_parent.set_as_dirty();
            return true;
        }
        return true;
    }

    // ---- a click ----
    m_drag_from = m_drag_to = mouse;
    m_drag_moved = false;
    if (m_mode == Mode::Ring) {
        m_drag = Drag::Ring;
        return true;
    }
    if (m_mode == Mode::Draw) {
        std::vector<PaintSurfaceClick>& ks = m_drawing.clicks;
        Vec2d px;
        if (ks.size() >= 3 && screen(v3(ks.front().p), px) && (px - mouse).norm() < GrabPx && visible(v3(ks.front().p))) {
            close_drawing();
            return true;
        }
        Vec3d p, n;
        if (!pick(mouse, p, n))
            return false;   // off the object the view turns
        PaintSurfaceClick k;
        put(k.p, p);
        put(k.n, n);
        m_message = !ks.empty() && n.dot(v3(ks.back().n)) < -0.35 ?
            _u8L("This point faces away from the last one: the line may go round the wrong side. Put a point in between.") : std::string();
        ks.push_back(k);
        m_drag = Drag::Pull;
        changed();
        return true;
    }

    // Edit: connectors first (they are drawn over everything), then points, then lines.
    int    curve = -1, item = -1;
    double best  = GrabPx + 3.;
    for (size_t c = 0; c < m_s.curves.size(); ++c) {
        const std::vector<Vec3d> s = sites_of(int(c));
        for (size_t i = 0; i < s.size(); ++i) {
            Vec2d px;
            if (screen(s[i], px) && (px - mouse).norm() < best) {
                best  = (px - mouse).norm();
                curve = int(c);
                item  = int(i);
            }
        }
    }
    if (curve >= 0) {
        std::vector<Vec3d> s = sites_of(curve);
        if (evt.AltDown()) {
            s.erase(s.begin() + item);
            set_sites(curve, std::move(s));
            return true;
        }
        m_s.selected = curve;
        m_drag       = Drag::Site;
        m_drag_i     = item;
        m_drag_sites = std::move(s);
        m_lines_dirty = true;
        return true;
    }
    if (evt.AltDown()) {   // another connector, where the cap was clicked
        Vec3d p;
        int   c = -1;
        if (m_shown == m_wanted && pick_cap(mouse, -1, p, c) && c < int(m_s.curves.size())) {
            const Joint& j = m_s.curves[size_t(c)].own ? m_s.curves[size_t(c)].joint : m_s.joint;
            if (j.connector != Connector::None) {
                std::vector<Vec3d> s = sites_of(c);
                s.push_back(p);
                set_sites(c, std::move(s));
            }
        }
        return true;   // Alt + click would select a single part of the object
    }
    if (m_s.selected >= 0 && m_s.selected < int(m_s.curves.size())) {
        PaintSurfacePath& path = m_s.curves[size_t(m_s.selected)].path;
        best = GrabPx;
        for (size_t i = 0; i < path.clicks.size(); ++i) {
            Vec2d px;
            if (screen(v3(path.clicks[i].p), px) && (px - mouse).norm() < best && visible(v3(path.clicks[i].p))) {
                best = (px - mouse).norm();
                item = int(i);
            }
        }
        if (item >= 0) {
            m_drag   = Drag::Point;
            m_drag_i = item;
            return true;
        }
    }
    Vec3d p, n;
    if (!pick(mouse, p, n))
        return false;
    // On a line: of the selected curve, a new point there (and it can be slid right away); of another one, selects it.
    int    seg = -1;
    double near_px = LinePx;
    for (size_t c = 0; c < m_s.curves.size(); ++c) {
        double    d = near_px;
        const int k = pick_line(mouse, int(c), d);
        if (k >= 0) {
            seg     = k;
            curve   = int(c);
            near_px = d;
        }
    }
    if (seg < 0)
        return false;
    if (curve != m_s.selected) {
        m_s.selected  = curve;
        m_lines_dirty = true;
        m_parent.set_as_dirty();
        m_drag = Drag::Ring == m_drag ? m_drag : Drag::None;
        return true;
    }
    remember();
    PaintSurfacePath& path = m_s.curves[size_t(curve)].path;
    std::vector<char> smooth(path.clicks.size());
    for (size_t i = 0; i < smooth.size(); ++i)
        smooth[i] = auto_handle(path, i);
    PaintSurfaceClick k;
    put(k.p, p);
    put(k.n, n);
    path.clicks.insert(path.clicks.begin() + seg + 1, k);
    smooth.insert(smooth.begin() + seg + 1, char(smooth[size_t(seg)] || smooth[size_t(seg + 1) % smooth.size()]));
    for (size_t i = 0; i < smooth.size(); ++i)
        if (smooth[i]) {
            const Vec3d h = natural_handle(path, i);
            put(path.clicks[i].out, h);
            put(path.clicks[i].in, Vec3d(-h));
        }
    m_drag   = Drag::Point;
    m_drag_i = seg + 1;
    changed();
    return true;
}

// =====================================================================================================================
// Preview
// =====================================================================================================================
void GLGizmoSurfaceCut::update_preview()
{
    if (m_running != 0 && m_job.valid() && m_job.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        Preview p = m_job.get();
        if (m_running == m_wanted) {
            m_preview    = std::move(p);
            m_shown      = m_running;
            m_caps_dirty = true;
        }
        m_running = 0;
        m_settle  = 4;   // the caps and the height of the panel need a few frames more, without waiting for the mouse
        m_parent.set_as_dirty();
    }
    if (m_s.curves.empty()) {
        if (m_shown != m_wanted) {
            m_preview    = Preview();
            m_shown      = m_wanted;
            m_caps_dirty = true;
        }
        return;
    }
    const bool dragging = m_drag == Drag::Point && m_drag_moved;   // while a point slides, only its line moves
    if (m_running == 0 && m_shown != m_wanted && !dragging && m_source != nullptr) {
        m_running = m_wanted;
        m_job     = std::async(std::launch::async, [source = m_source, curves = m_s.curves, joint = m_s.joint]() {
            try {
                return source->preview(curves, joint);
            } catch (const std::exception& e) {
                Preview p;
                p.error = e.what();
                return p;
            }
        });
    }
    if (m_running != 0 || m_settle > 0)
        m_parent.schedule_animation_frame(50);   // schedule_extra_frame() wakes the app up but does not paint
    if (m_settle > 0)
        --m_settle;
}

void GLGizmoSurfaceCut::update_lines()
{
    if (!m_lines_dirty)
        return;
    m_lines_dirty = false;
    m_dense.clear();
    m_lines.clear();
    if (m_source == nullptr || m_source->empty())
        return;
    std::vector<const PaintSurfacePath*> paths;
    for (const Curve& c : m_s.curves)
        paths.push_back(&c.path);
    if (m_mode == Mode::Draw && m_drawing.clicks.size() >= 2)
        paths.push_back(&m_drawing);
    const double unit = 1. / std::max(1e-6, std::cbrt(std::abs(m_source->to_mm().linear().determinant())));   // 1 mm in the object frame
    for (const PaintSurfacePath* path : paths) {
        m_dense.push_back(paint_surface_curve(m_source->aabb(), *path));
        const std::vector<PaintSurfaceSample>& c = m_dense.back();
        GLModel::Geometry g;
        g.format = { GLModel::Geometry::EPrimitiveType::Triangles, GLModel::Geometry::EVertexLayout::P3 };
        for (size_t i = 0; i < c.size(); ++i) {   // a strip 0.12 mm off the surface, depth tested: what is behind stays behind
            const Vec3d t = c[std::min(i + 1, c.size() - 1)].p - c[i > 0 ? i - 1 : 0].p;
            Vec3d       l = t.cross(c[i].n);
            l = l.squaredNorm() > 1e-20 ? Vec3d(l.normalized() * 0.22 * unit) : Vec3d::Zero();
            const Vec3d o = c[i].p + c[i].n * 0.12 * unit;
            g.add_vertex(Vec3f((o + l).cast<float>()));
            g.add_vertex(Vec3f((o - l).cast<float>()));
            if (i > 0) {
                const unsigned k = unsigned(2 * i);
                g.add_triangle(k - 2, k - 1, k);
                g.add_triangle(k - 1, k + 1, k);
            }
        }
        m_lines.emplace_back();
        if (c.size() >= 2)
            m_lines.back().init_from(std::move(g));
    }
}

void GLGizmoSurfaceCut::on_render()
{
    if (!refresh())
        return;
    update_lines();
    if (m_caps_dirty) {
        m_caps_dirty = false;
        m_caps.reset();
        m_caps_bad.reset();
        m_pins.reset();
        // The caps that cannot be cut apart from the others: it has to be seen which one is wrong.
        indexed_triangle_set good, bad;
        good.vertices = bad.vertices = m_preview.caps.vertices;
        size_t f = 0;
        for (size_t c = 0; c < m_preview.cap_facets.size(); ++c) {
            bool wrong = false;
            for (const Warning& w : m_preview.warnings)
                wrong |= w.serious && (w.curve == int(c) || w.curve < 0);
            for (int k = 0; k < m_preview.cap_facets[c] && f < m_preview.caps.indices.size(); ++k, ++f)
                (wrong ? bad : good).indices.push_back(m_preview.caps.indices[f]);
        }
        if (!good.indices.empty())
            m_caps.init_from(good);
        if (!bad.indices.empty())
            m_caps_bad.init_from(bad);
        if (!m_preview.pins.indices.empty())
            m_pins.init_from(m_preview.pins);
    }
    GLShaderProgram* shader = wxGetApp().get_shader("flat");
    if (shader == nullptr)
        return;
    const Camera&   camera   = wxGetApp().plater()->get_camera();
    const GLboolean was_cull = ::glIsEnabled(GL_CULL_FACE), was_depth = ::glIsEnabled(GL_DEPTH_TEST), was_blend = ::glIsEnabled(GL_BLEND);
    glsafe(::glDisable(GL_CULL_FACE));
    glsafe(::glEnable(GL_BLEND));
    glsafe(::glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA));
    shader->start_using();
    shader->set_uniform("view_model_matrix", camera.get_view_matrix() * to_world());
    shader->set_uniform("projection_matrix", camera.get_projection_matrix());
    glsafe(::glEnable(GL_DEPTH_TEST));
    for (size_t i = 0; i < m_lines.size(); ++i) {
        const bool drawing = i >= m_s.curves.size(), on = int(i) == m_s.selected;
        m_lines[i].set_color(drawing ? ColorRGBA(1.f, 1.f, 1.f, 1.f) : on ? ColorRGBA(1.f, 0.9f, 0.2f, 1.f) : ColorRGBA(0.2f, 0.95f, 0.4f, 1.f));
        m_lines[i].render();
    }
    // The caps are inside the object: drawn through it. Faded while they are not the ones of what is on screen.
    const float fresh = m_shown == m_wanted ? 1.f : 0.45f;
    glsafe(::glDisable(GL_DEPTH_TEST));
    if (m_caps.is_initialized()) {
        m_caps.set_color(ColorRGBA(0.2f, 0.85f, 0.35f, 0.40f * fresh));
        m_caps.render();
    }
    if (m_caps_bad.is_initialized()) {
        m_caps_bad.set_color(ColorRGBA(0.95f, 0.75f, 0.1f, 0.45f * fresh));
        m_caps_bad.render();
    }
    if (m_pins.is_initialized() && m_drag != Drag::Site) {
        m_pins.set_color(ColorRGBA(1.f, 0.6f, 0.15f, 0.65f * fresh));
        m_pins.render();
    }
    shader->stop_using();
    if (was_depth) glsafe(::glEnable(GL_DEPTH_TEST)); else glsafe(::glDisable(GL_DEPTH_TEST));
    if (was_cull) glsafe(::glEnable(GL_CULL_FACE)); else glsafe(::glDisable(GL_CULL_FACE));
    if (was_blend) glsafe(::glEnable(GL_BLEND)); else glsafe(::glDisable(GL_BLEND));
}

// =====================================================================================================================
// Panel
// =====================================================================================================================
void GLGizmoSurfaceCut::render_overlay(ImDrawList* dl)
{
    auto im = [](const Vec2d& p) { return ImVec2(float(p.x()), float(p.y())); };
    const float r = 0.32f * neo_u();
    if (m_drag == Drag::Ring)
        dl->AddLine(im(m_drag_from), im(m_drag_to), IM_COL32(60, 240, 110, 255), 2.f);
    const PaintSurfacePath* path = m_mode == Mode::Draw ? &m_drawing :
        m_mode == Mode::Edit && m_s.selected >= 0 && m_s.selected < int(m_s.curves.size()) ? &m_s.curves[size_t(m_s.selected)].path : nullptr;
    if (path != nullptr)
        for (size_t i = 0; i < path->clicks.size(); ++i) {
            Vec2d px;
            if (!screen(v3(path->clicks[i].p), px) || !visible(v3(path->clicks[i].p)))
                continue;
            const bool first = m_mode == Mode::Draw && i == 0 && path->clicks.size() >= 3;   // the one that closes it
            const ImVec2 a(float(px.x()) - r, float(px.y()) - r), b(float(px.x()) + r, float(px.y()) + r);
            dl->AddRectFilled(a, b, first ? IM_COL32(0, 200, 180, 255) : IM_COL32(255, 230, 60, 255), 2.f);
            dl->AddRect(a, b, IM_COL32(0, 0, 0, 200), 2.f);
        }
    if (m_mode == Mode::Edit)
        for (size_t c = 0; c < m_s.curves.size(); ++c) {
            const bool               dragged = m_drag == Drag::Site && int(c) == m_s.selected;
            const std::vector<Vec3d> s       = dragged ? m_drag_sites : sites_of(int(c));
            for (size_t i = 0; i < s.size(); ++i) {
                Vec2d px;
                if (!screen(s[i], px))
                    continue;
                dl->AddCircleFilled(im(px), 1.25f * r, dragged && int(i) == m_drag_i ? IM_COL32(255, 235, 90, 255) : IM_COL32(255, 150, 40, 255), 20);
                dl->AddCircle(im(px), 1.25f * r, IM_COL32(0, 0, 0, 190), 20, 1.4f);
            }
        }
    if (m_shown == m_wanted)
        for (const Warning& w : m_preview.warnings)
            if (w.serious)
                for (const Vec3d& p : w.where) {
                    Vec2d px;
                    if (screen(p, px))
                        dl->AddCircleFilled(im(px), 2.5f, IM_COL32(255, 50, 50, 255), 8);
                }
}

bool GLGizmoSurfaceCut::joint_controls(Joint& j, bool by_hand)
{
    bool        ch  = false;
    const float u   = neo_u(), gap = 0.25f * u;
    auto choices = [&](const char* id, int per_row, std::initializer_list<std::pair<std::string, std::string>> items, int current) {
        const int   cols = per_row > 0 ? per_row : int(items.size());
        const float w    = (ImGui::GetContentRegionAvail().x - gap * float(cols - 1)) / float(cols);
        int         i   = 0, out = current;
        ImGui::PushID(id);
        for (const auto& it : items) {
            if (i % cols != 0)
                ImGui::SameLine(0.f, gap);
            if (neo_text_button(it.first.c_str(), i == current ? NeoBtn::Accent : NeoBtn::Normal, false, Glyph::Plus, w))
                out = i;
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", it.second.c_str());
            ++i;
        }
        ImGui::PopID();
        return out;
    };
    const float col = neo_label_col_for({ _u8L("Per cut"), _u8L("Clearance"), _u8L("Thickness"), _u8L("Tilt side"), _u8L("Bulge") });
    auto row = [&](const char* id, const std::string& cap, double& v, float lo, float hi, const char* fmt, const std::string& tip) {
        float f = float(v);
        if (neo_row_slider(id, cap.c_str(), &f, lo, hi, fmt, tip.c_str(), col)) {
            v  = std::clamp(double(f), double(lo), double(hi));
            ch = true;
        }
    };
    // ---- the shape of the cut ----
    const int curve = m_s.selected >= 0 && m_s.selected < int(m_preview.bases.size()) ? m_s.selected : 0;
    const NeoCut::Base base = m_shown == m_wanted && curve < int(m_preview.bases.size()) ? m_preview.bases[size_t(curve)] : NeoCut::Base();
    const int shape = choices("##shape", 0, { { _u8L("Easy print"), _u8L("Goes into the object and ends in a flat base: the piece prints lying on it.\nIt tries many depths and tilts and keeps the one with the least support,\nroom for the connectors and nothing that catches on the way out.") },
                                           { _u8L("Flat base"), _u8L("The same flat base, set by hand.\nIt starts from the one Easy print found.") },
                                           { _u8L("Curved"), _u8L("The thinnest cap that joins the curve, with no flat base.\nFor pieces that are glued, or when there is no room inside.") } }, int(j.shape));
    if (shape != int(j.shape)) {
        if (NeoCut::Shape(shape) == NeoCut::Shape::FlatBase && j.shape == NeoCut::Shape::EasyPrint && base.flat) {
            j.depth     = base.depth;
            j.wall      = base.wall;
            j.tilt_up   = base.tilt_up;
            j.tilt_side = base.tilt_side;
        }
        j.shape = NeoCut::Shape(shape);
        ch      = true;
    }
    if (j.shape == NeoCut::Shape::FlatBase) {
        row("dep", _u8L("Depth"), j.depth, 0.f, 60.f, "%.1f mm", _u8L("How far the flat base goes in, from the deepest point of the curve.\nDeeper: the piece takes more from inside and there is room for longer connectors."));
        row("wal", _u8L("Wall"), j.wall, 20.f, 88.f, "%.0f deg", _u8L("Angle between the wall and the flat base.\n45: both pieces print without support in there.\n88: almost straight down, with the biggest base."));
        row("tup", _u8L("Tilt up"), j.tilt_up, -65.f, 65.f, "%.0f deg", _u8L("Turns the flat base up or down.\nThe pieces come apart in that direction, and the piece prints standing on it."));
        row("tsd", _u8L("Tilt side"), j.tilt_side, -65.f, 65.f, "%.0f deg", _u8L("Turns the flat base to one side."));
    }
    if (j.shape == NeoCut::Shape::Curved)
        row("blg", _u8L("Bulge"), j.bulge, -20.f, 20.f, "%.1f mm", _u8L("Curves the cut: positive goes into the bigger piece, negative into the smaller one.\nUse it when the cap comes out of the object (red dots)."));
    row("gap", _u8L("Gap"), j.gap, 0.f, 1.f, "%.2f mm", _u8L("Space between the two faces. The edge stays closed:\nthe seam looks tight outside and the inside does not stop it from closing."));

    // ---- connectors ----
    neo_section(_u8L("Connectors").c_str());
    const bool was_click = NeoCut::clicks(j.connector);
    const int  now  = j.connector == Connector::FlippedPin ? int(Connector::Pin) : j.connector == Connector::FlippedSnap ? int(Connector::Snap) : int(j.connector);
    const Connector kind[6] = { Connector::None, Connector::Pin, Connector::Dowel, Connector::Clip, Connector::Snap, Connector::Magnet };
    int at = 0;
    for (int i = 0; i < 6; ++i)
        if (int(kind[i]) == now) at = i;
    const int c = choices("##con", 3, { { _u8L("None"), _u8L("No connectors, to glue.") },
                                     { _u8L("Pin"), _u8L("One piece has the pin, the other one its hole.") },
                                     { _u8L("Dowel"), _u8L("A hole in both pieces and a loose pin, printed apart.") },
                                     { _u8L("Clip"), _u8L("A loose clip with two arms at each end: push it in and it clicks, no glue.\nThe strongest: it prints lying down, with its layers along the arms,\nand both pieces keep a clean flat face.") },
                                     { _u8L("Snap"), _u8L("The same click, but the arms grow from one of the pieces: nothing loose.\nWeaker if that piece prints with the arms standing up.") },
                                     { _u8L("Magnet"), _u8L("A round hole in both pieces for a disc magnet, to glue in.\nOn and off as often as you like, with no wear.") } }, at);
    if (c != at) {
        j.connector = kind[c];
        const bool click = NeoCut::clicks(j.connector);   // sizes left as they came go to the ones of the new kind
        if (click && !was_click && j.size == 6. && j.length == 5.) { j.size = 8.; j.length = 10.; }
        if (!click && was_click && j.connector != Connector::None && j.size == 8. && j.length == 10.) { j.size = 6.; j.length = 5.; }
        ch = true;
    }
    if (j.connector != Connector::None) {
        const bool click = NeoCut::clicks(j.connector), magnet = j.connector == Connector::Magnet;
        if (magnet) {
            const double sizes[6][2] = { { 5., 2. }, { 6., 2. }, { 6., 3. }, { 8., 3. }, { 10., 2. }, { 10., 3. } };
            int s = -1;
            for (int i = 0; i < 6; ++i)
                if (sizes[i][0] == j.magnet_d && sizes[i][1] == j.magnet_h) s = i;
            const std::string tip = _u8L("Across x thick, in mm: the usual disc magnets.\nFor any other, set Diameter and Height below.");
            const int n = choices("##magnet", 3, { { "5 x 2", tip }, { "6 x 2", tip }, { "6 x 3", tip }, { "8 x 3", tip }, { "10 x 2", tip }, { "10 x 3", tip } }, s);
            if (n != s) { j.magnet_d = sizes[n][0]; j.magnet_h = sizes[n][1]; ch = true; }
        } else if (!click) {
            const int sides[4] = { 24, 6, 4, 3 };
            int       s        = 0;
            for (int i = 0; i < 4; ++i)
                if (sides[i] == j.sides) s = i;
            const std::string tip = _u8L("The section of the pin. Any of them but Round keeps the pieces from turning.");
            const int n = choices("##sides", 0, { { _u8L("Round"), tip }, { _u8L("Hex"), tip }, { _u8L("Square"), tip }, { _u8L("Triangle"), tip } }, s);
            if (n != s) { j.sides = sides[n]; ch = true; }
        } else {
            const std::string tip = _u8L("How hard it is to push in and to pull out: thicker arms and a bigger hook.\nFirm bends the plastic more: better in PETG.");
            const int n = choices("##click", 0, { { _u8L("Soft click"), tip }, { _u8L("Medium"), tip }, { _u8L("Firm"), tip } }, j.strength);
            if (n != j.strength) { j.strength = n; ch = true; }
            bool apart = !j.permanent;
            if (neo_row_toggle("comes", _u8L("Comes apart").c_str(), &apart, _u8L("On: the hook has a ramp on the way back, a firm pull takes the pieces apart.\nOff: the hook is square. Once in, it stays in.").c_str())) { j.permanent = !apart; ch = true; }
        }
        if (j.connector != Connector::Dowel && j.connector != Connector::Clip && !magnet) {
            bool other = j.connector == Connector::FlippedPin || j.connector == Connector::FlippedSnap;
            if (neo_row_toggle("other", _u8L("On the other piece").c_str(), &other, _u8L("Off: it grows from the piece that keeps its place, and the other can lie on its flat base.\nOn: it sticks out of the piece that is cut off, which then cannot lie flat.").c_str())) {
                j.connector = click ? (other ? Connector::FlippedSnap : Connector::Snap) : (other ? Connector::FlippedPin : Connector::Pin);
                ch          = true;
            }
        }
        if (!by_hand) {
            double k = j.count;
            row("cnt", _u8L("Per cut"), k, 0.f, 8.f, j.count == 0 ? "auto" : "%.0f", _u8L("How many connectors on each cut, spread over it.\n0: as many as its size asks for, from 1 to 4."));
            j.count = int(std::lround(k));
        }
        if (magnet) {
            row("mgd", _u8L("Diameter"), j.magnet_d, 2.f, 20.f, "%.1f mm", _u8L("Across the magnet itself. The hole adds the clearance.\nIf it does not fit, the next smaller magnet on sale is used, and it says so."));
            row("mgh", _u8L("Height"), j.magnet_h, 0.5f, 10.f, "%.1f mm", _u8L("How thick the magnet is.\nThe hole goes a hair deeper, so that the two faces always close."));
            row("mgc", _u8L("Clearance"), j.magnet_clearance, 0.f, 0.4f, "%.2f mm", _u8L("Space around the magnet, on each side.\n0.05: pressed in. 0.10: to glue. 0.15: easy, with epoxy.\nPrinters differ: try one hole first."));
            if (neo_row_toggle("guide", _u8L("Guide pin").c_str(), &j.guide_pin, _u8L("When a cut has room for only one magnet, adds a small pin next to it:\na round magnet does not stop the piece from turning.\nWith two or more it is not needed.").c_str()))
                ch = true;
            ImGui::PushStyleColor(ImGuiCol_Text, neo_col(NeoCol::TextDim));
            ImGui::TextWrapped("%s", _u8L("Mind the poles. Stack your magnets and draw a mark on the top of each one. In the piece with a small dot next to the hole, glue them mark up. In the other piece, mark down.").c_str());
            ImGui::PopStyleColor();
        } else {
        row("size", _u8L("Size"), j.size, click ? 4.5f : 1.6f, 30.f, "%.1f mm", _u8L("Across the connector. If it does not fit it gets smaller on its own."));
        row("len", _u8L("Length"), j.length, click ? 6.f : 1.f, 40.f, "%.1f mm", click ? _u8L("How far it goes into each piece.\nLonger arms bend with less effort and break less.") : _u8L("How far the pin goes into the other piece."));
        if (click)
            row("thk", _u8L("Thickness"), j.thickness, 0.f, 20.f, j.thickness == 0. ? "auto" : "%.1f mm", _u8L("The other side of the clip. Thicker holds more.\n0: half its size."));
        row("clr", _u8L("Clearance"), j.clearance, 0.f, 0.6f, "%.2f mm", _u8L("Space around the connector, on each side.\n0.1 is tight, 0.15 to 0.2 is right for most printers, 0.3 is loose."));
        }
        double strain = 0.;
        if (click && m_shown == m_wanted)
            for (const NeoCut::Site& q : m_preview.sites)
                strain = std::max(strain, q.strain);
        if (strain > 0.) {   // PLA gives at 2.9 % and PETG at 5.1 %: 70 % of that once, less if it goes on and off; half with the layers across the arm
            const double x = j.connector == Connector::Clip ? strain : 2. * strain;
            char b[32];
            std::snprintf(b, sizeof(b), "%.1f %%", strain);
            const std::string t = GUI::format(_L("Each arm stretches %1%: "), b) + (x <= 1.25 ? _u8L("fine in PLA and PETG, on and off.") : x <= 2.05 ? _u8L("PLA a few times, PETG on and off.") :
                                  x <= 3.5 ? _u8L("PETG only, PLA could crack.") : _u8L("too much. Make it longer, or a softer click."));
            if (x <= 2.05) {
                ImGui::PushStyleColor(ImGuiCol_Text, neo_col(NeoCol::TextDim));
                ImGui::TextWrapped("%s", t.c_str());
                ImGui::PopStyleColor();
            } else
                neo_warn_row("##strain", t.c_str(), nullptr);
        }
    }
    return ch;
}

void GLGizmoSurfaceCut::on_render_input_window(float x, float y, float bottom_limit)
{
    const float u = neo_u(), win_w = 20.f * u;
    GizmoImguiSetNextWIndowPos(x, y, ImGuiCond_Always, 0.f, 0.f);
    // On a small screen it scrolls: the Cut button is at the bottom and must never be out of reach.
    ImGui::SetNextWindowSizeConstraints(ImVec2(win_w, 0.f), ImVec2(win_w, std::max(12.f * u, bottom_limit - y - 0.5f * u)));
    neo_push_window_style();
    GizmoImguiBegin(on_get_name(), ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse);
    ImGui::SetWindowSize(ImVec2(win_w, 0.f), ImGuiCond_Always);
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x);   // less when it scrolls
    neo_push_panel_style();
    render_panel_body(win_w);
    neo_pop_panel_style();
    ImGui::PopTextWrapPos();
    GizmoImguiEnd();
    neo_pop_window_style();
}

void GLGizmoSurfaceCut::render_panel_body(float)
{
    auto dim = [](const std::string& t) {
        ImGui::PushStyleColor(ImGuiCol_Text, neo_col(NeoCol::TextDim));
        ImGui::TextWrapped("%s", t.c_str());
        ImGui::PopStyleColor();
    };
    if (!refresh()) {
        dim(_u8L("Select one object with a solid part."));
        return;
    }
    update_preview();
    render_overlay(ImGui::GetBackgroundDrawList());
    const float u = neo_u(), gap = 0.3f * u;

    // ---- the curves ----
    neo_section(_u8L("Curves").c_str());
    const float half = (ImGui::GetContentRegionAvail().x - gap) * 0.5f;
    if (neo_text_button((_u8L("Ring") + "##ring").c_str(), m_mode == Mode::Ring ? NeoBtn::Accent : NeoBtn::Normal, false, Glyph::Plus, half))
        set_mode(m_mode == Mode::Ring ? Mode::Edit : Mode::Ring);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", _u8L("Ring\nDrag a line across a neck, an arm or a tail: the curve goes all the way round.\nThen slide its points to adjust it.").c_str());
    ImGui::SameLine(0.f, gap);
    if (neo_text_button((_u8L("Draw") + "##draw").c_str(), m_mode == Mode::Draw ? NeoBtn::Accent : NeoBtn::Normal, false, Glyph::Plus, half))
        set_mode(m_mode == Mode::Draw ? Mode::Edit : Mode::Draw);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", _u8L("Draw\nClick point by point around the zone to separate, turning the view as you go.\nClick and drag pulls out a curve. The first point closes it.").c_str());
    if (m_mode == Mode::Ring)
        dim(_u8L("Drag a line across the object, where you want the cut."));
    if (m_mode == Mode::Draw) {
        dim(GUI::format(_L("%1% points. Drag off the object to turn the view."), m_drawing.clicks.size()));
        m_imgui->disabled_begin(m_drawing.clicks.size() < 3);
        if (neo_text_button((_u8L("Close curve") + "##close").c_str(), NeoBtn::Accent, false, Glyph::Plus, half))
            close_drawing();
        m_imgui->disabled_end();
        ImGui::SameLine(0.f, gap);
        if (neo_text_button((_u8L("Cancel") + "##cancel").c_str(), NeoBtn::Ghost, false, Glyph::Plus, half))
            set_mode(Mode::Edit);
    }
    int remove = -1;
    for (size_t i = 0; i < m_s.curves.size(); ++i) {
        ImGui::PushID(int(i));
        bool bad = false;
        if (m_shown == m_wanted)
            for (const Warning& w : m_preview.warnings)
                bad |= w.serious && w.curve == int(i);
        const float bin = 1.75f * u;
        const std::string label = GUI::format(_L("Cut %1%"), i + 1) + (m_s.curves[i].own ? " *" : "") + "##cut";
        if (neo_text_button(label.c_str(), int(i) == m_s.selected ? NeoBtn::Accent : NeoBtn::Normal, bad, Glyph::Warn, ImGui::GetContentRegionAvail().x - bin - gap)) {
            m_s.selected  = int(i) == m_s.selected ? -1 : int(i);
            m_lines_dirty = true;
            m_parent.set_as_dirty();
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", _u8L("Select this curve to slide its points.\nClick on its line to add one.").c_str());
        ImGui::SameLine(0.f, gap);
        if (neo_glyph_button("##del", bin, Glyph::Trash, true, _u8L("Remove this curve").c_str()))
            remove = int(i);
        ImGui::PopID();
    }
    if (remove >= 0)
        remove_curve(remove);
    if (m_s.curves.empty() && m_mode == Mode::Edit)
        dim(_u8L("No curves yet."));
    if (!m_message.empty())
        neo_warn_row("##msg", m_message.c_str(), nullptr);

    // ---- how they join ----
    neo_section(_u8L("Cut shape").c_str());
    Curve* sel = m_s.selected >= 0 && m_s.selected < int(m_s.curves.size()) ? &m_s.curves[size_t(m_s.selected)] : nullptr;
    if (sel != nullptr && (m_s.curves.size() > 1 || sel->own)) {
        bool own = sel->own;
        if (neo_row_toggle("own", GUI::format(_L("Cut %1%: its own settings"), m_s.selected + 1).c_str(), &own,
                           _u8L("On: what you change below is only for this cut.\nOff: it follows the settings of all the cuts.").c_str())) {
            remember();
            sel->own   = own;
            sel->joint = m_s.joint;
            changed();
        }
    }
    const State before = m_s;
    Joint&      joint  = sel != nullptr && sel->own ? sel->joint : m_s.joint;
    if (joint_controls(joint, sel != nullptr && sel->by_hand)) {
        if (!m_slider_step) {   // one step of undo for the whole drag of a slider
            m_undo.push_back(before);
            m_slider_step = true;
        }
        changed();
    }
    if (!ImGui::IsMouseDown(0))
        m_slider_step = false;
    if (joint.connector != Connector::None && !m_s.curves.empty()) {
        if (sel != nullptr && sel->by_hand) {
            dim(GUI::format(_L("%1% connectors placed by hand."), sel->sites.size()));
            if (neo_text_button((_u8L("Place them for me") + "##auto").c_str(), NeoBtn::Ghost)) {
                remember();
                sel->by_hand = false;
                sel->sites.clear();
                changed();
            }
        } else
            dim(_u8L("Drag a connector to move it. Alt + click on the cap adds one, Alt + click on a connector removes it."));
    }

    // ---- result ----
    if (!m_s.curves.empty()) {
        neo_section(_u8L("Result").c_str());
        if (m_shown != m_wanted)
            dim(_u8L("Working it out..."));
        else {
            if (!m_preview.ok)
                neo_warn_row("##err", _u8L(m_preview.error).c_str(), nullptr);
            else {
                std::string t;
                for (double v : m_preview.volumes) {
                    char b[32];
                    std::snprintf(b, sizeof(b), "%s%.1f", t.empty() ? "" : " + ", v / 1000.);
                    t += b;
                }
                dim(GUI::format(_L("%1% pieces: %2% cm3"), m_preview.volumes.size(), t));
                std::map<std::pair<double, double>, int> bag;   // what to have at hand: two magnets per site
                for (const NeoCut::Site& q : m_preview.sites)
                    if (q.fits && q.curve >= 0 && q.curve < int(m_s.curves.size()) && (m_s.curves[size_t(q.curve)].own ? m_s.curves[size_t(q.curve)].joint : m_s.joint).connector == Connector::Magnet)
                        bag[{ q.size, q.length }] += 2;
                for (const auto& b : bag) {
                    char c[48];
                    std::snprintf(c, sizeof(c), "%d of %g x %g mm", b.second, b.first.first, b.first.second);
                    dim(GUI::format(_L("Magnets: %1%"), c));
                }
                if (m_preview.laid > 0) {
                    char b[32];
                    std::snprintf(b, sizeof(b), "%.0f", m_preview.support / 100.);
                    dim(GUI::format(_L("%1% on a flat base, %2% cm2 need support"), m_preview.laid, b));
                }
            }
            for (size_t i = 0; i < m_preview.warnings.size(); ++i) {
                const Warning& w = m_preview.warnings[i];
                if (!m_preview.ok && w.text == m_preview.error)
                    continue;
                neo_warn_row(("##w" + std::to_string(i)).c_str(), ((w.curve >= 0 ? GUI::format(_L("Cut %1%"), w.curve + 1) + ": " : std::string()) + _u8L(w.text)).c_str(),
                             nullptr, w.serious);
            }
        }
    }
    neo_row_toggle("parts", _u8L("Keep as one object").c_str(), &m_as_parts, _u8L("On: the pieces are parts of one object, in place.\nOff: each piece is an object of its own.").c_str());
    if (!m_as_parts)
        neo_row_toggle("apart", _u8L("Lay the pieces apart").c_str(), &m_lay_apart, _u8L("Puts the pieces side by side on the plate.\nOff: each one stays where it was.").c_str());
    if (!m_as_parts && m_lay_apart)
        neo_row_toggle("flat", _u8L("Each one on its flat base").c_str(), &m_lay_flat, _u8L("Turns each piece to lie on the flat base of its cut, ready to print.\nOff: they keep the way they were facing.").c_str());
    ImGui::Spacing();
    const float w2 = (ImGui::GetContentRegionAvail().x - gap) * 0.5f;
    m_imgui->disabled_begin(m_undo.empty());
    if (neo_text_button((_u8L("Undo") + "##undo").c_str(), NeoBtn::Ghost, false, Glyph::Plus, w2))
        local_undo();
    m_imgui->disabled_end();
    ImGui::SameLine(0.f, gap);
    m_imgui->disabled_begin(m_s.curves.empty() || m_shown != m_wanted || m_preview.serious() || m_mode != Mode::Edit);
    if (neo_text_button((_u8L("Cut") + "##do").c_str(), NeoBtn::Accent, false, Glyph::Plus, w2))
        do_cut();
    m_imgui->disabled_end();
}

void GLGizmoSurfaceCut::do_cut()
{
    const ModelObject* o = object();
    if (o == nullptr || m_s.curves.empty())
        return;
    // Out of the ImGui frame: the cut closes the gizmo and rebuilds the scene.
    wxGetApp().CallAfter([this, id = o->id(), inst = m_parent.get_selection().get_instance_idx(), s = m_s, as_parts = m_as_parts, apart = m_lay_apart, flat = m_lay_flat]() {
        Plater* plater = wxGetApp().plater();
        int     idx    = -1;
        for (size_t i = 0; i < plater->model().objects.size(); ++i)
            if (plater->model().objects[i]->id() == id)
                idx = int(i);
        if (get_state() != On || idx < 0 || inst < 0)
            return;
        Model       out;
        std::string error;
        bool        ok = false;
        {
            wxBusyCursor wait;
            try {
                ok = NeoCut::cut(*plater->model().objects[size_t(idx)], size_t(inst), s.curves, s.joint, as_parts, !as_parts && apart, flat, out, error);
            } catch (const std::exception& e) {
                error = e.what();
            }
        }
        if (!ok) {   // nothing has been touched
            m_message = _u8L(error);
            m_parent.set_as_dirty();
            return;
        }
        if (!as_parts && apart)
            if (PartPlate* plate = plater->get_partplate_list().get_curr_plate(); plate != nullptr)
                lay_in_rows(out.objects, size_t(inst), plater->model().objects[size_t(idx)]->instance_bounding_box(size_t(inst)).center(), plate->get_bounding_box());
        m_parent.reset_all_gizmos();   // keeps the curves of this object: undoing the cut brings them back
        Plater::TakeSnapshot snapshot(plater, _u8L("Surface Cut"));
        plater->apply_cut_object_to_model(size_t(idx), out.objects);
    });
}

} // namespace GUI
} // namespace Slic3r
