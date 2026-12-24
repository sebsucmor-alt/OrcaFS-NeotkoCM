// NEOTKO_SURFACECUT_TAG (22-dic-2026) — Surface Cut: split an object into pieces along closed curves drawn on its
// surface (a neck, an arm, an ear), with connectors. Owner doc: docs/WIP/SURFACE_CUT.md. Engine: libslic3r/SurfaceCut.
#ifndef slic3r_GLGizmoSurfaceCut_hpp_
#define slic3r_GLGizmoSurfaceCut_hpp_

#include "GLGizmoBase.hpp"
#include "slic3r/GUI/GLModel.hpp"
#include "libslic3r/ObjectID.hpp"
#include "libslic3r/PaintClay.hpp"
#include "libslic3r/SurfaceCut.hpp"

#include <future>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

struct ImDrawList;

namespace Slic3r {
class ModelObject;
class ModelInstance;
namespace GUI {

// Ring: drag a line across the object, the curve goes all the way round. Draw: click point by point, turning the view
// in between. Then points slide, connectors are dragged on the cap, and Cut makes the pieces.
// The curves live in the object frame, so they follow the object. They are kept per object while the app runs (also after
// undoing a Cut), not in the project.
class GLGizmoSurfaceCut : public GLGizmoBase
{
public:
    GLGizmoSurfaceCut(GLCanvas3D& parent, const std::string& icon_filename, unsigned int sprite_id);

    bool on_mouse(const wxMouseEvent& evt) override;
    void data_changed(bool is_serializing) override;
    bool local_undo();              // Ctrl+Z: the last step in here, before the project's. True = it was for us
    bool on_key_code(int key_code); // Esc, Enter, Delete. True = used

protected:
    bool               on_init() override;
    std::string        on_get_name() const override;
    bool               on_is_activable() const override;
    CommonGizmosDataID on_get_requirements() const override;
    void               on_set_state() override;
    void               on_render() override;
    void               on_render_input_window(float x, float y, float bottom_limit) override;

private:
    enum class Mode { Edit, Ring, Draw };
    enum class Drag { None, Ring, Pull, Point, Site };
    struct State
    {
        std::vector<NeoCut::Curve> curves;
        NeoCut::Joint              joint;      // of all the cuts without their own
        int                            selected = -1;
    };

    // ---- object ----
    const ModelObject*   object() const;
    const ModelInstance* instance() const;
    bool                 refresh();         // follows the selection and the object; false = nothing to work on
    Transform3d          to_world() const;  // object frame -> scene
    // ---- picking (object frame) ----
    bool ray(const Vec2d& mouse, Vec3d& from, Vec3d& dir) const;
    bool pick(const Vec2d& mouse, Vec3d& p, Vec3d& n) const;
    bool screen(const Vec3d& p, Vec2d& px) const;
    bool visible(const Vec3d& p) const;
    bool pick_cap(const Vec2d& mouse, int curve, Vec3d& p, int& hit_curve) const;
    int  pick_line(const Vec2d& mouse, int curve, double& dist) const; // segment under the mouse, -1 = none
    // ---- edits ----
    void remember();                        // a step of undo, before changing anything
    void changed();                         // curves or settings changed: lines and preview again
    void set_mode(Mode m);
    void add_ring(const Vec2d& a, const Vec2d& b);
    void close_drawing();
    void remove_curve(int i);
    std::vector<Vec3d> sites_of(int curve) const;
    void set_sites(int curve, std::vector<Vec3d> sites);
    static bool auto_handle(const PaintSurfacePath& path, size_t i);
    // ---- preview ----
    void update_preview();
    void update_lines();
    void do_cut();
    // ---- panel ----
    void render_panel_body(float win_w);
    bool joint_controls(NeoCut::Joint& j, bool sites_by_hand);
    void render_overlay(ImDrawList* dl);

    State                                 m_s;
    std::vector<State>                    m_undo;
    std::map<ObjectID, State>             m_sessions;
    ObjectID                              m_object_id;
    size_t                                m_source_key = 0;
    std::shared_ptr<const NeoCut::Source> m_source;

    Mode             m_mode = Mode::Edit;
    PaintSurfacePath m_drawing;
    Drag             m_drag = Drag::None;
    int              m_drag_i = -1;        // point or connector being dragged
    std::vector<Vec3d> m_drag_sites;
    Vec2d            m_drag_from = Vec2d::Zero(), m_drag_to = Vec2d::Zero();
    bool             m_drag_moved = false;
    bool             m_slider_step = false; // a slider is being dragged: one step of undo for all of it

    std::string                                        m_message;
    int                                                m_wanted = 0, m_running = 0, m_shown = 0;
    int                                                m_settle = 0;   // frames still to paint after a preview arrives
    std::future<NeoCut::Preview>                   m_job;
    NeoCut::Preview                                m_preview;
    std::vector<std::vector<PaintSurfaceSample>>       m_dense;       // one per curve, the drawing last
    bool                                               m_lines_dirty = true, m_caps_dirty = true;
    std::vector<GLModel>                               m_lines;
    GLModel                                            m_caps, m_caps_bad, m_pins;

    bool m_lay_apart = true;
    bool m_lay_flat  = true;   // apart: each piece on its flat base
    bool m_as_parts  = false;
};

} // namespace GUI
} // namespace Slic3r

#endif // slic3r_GLGizmoSurfaceCut_hpp_
