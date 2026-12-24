#ifndef slic3r_GLGizmoMmuSegmentation_hpp_
#define slic3r_GLGizmoMmuSegmentation_hpp_

#include "GLGizmoPainterBase.hpp"
#include "slic3r/GUI/GLTexture.hpp"   // NEOTKO_SURFACE_TAG — pattern previews
#include "libslic3r/MixedFilament.hpp"
#include "libslic3r/ObjectID.hpp"
#include "libslic3r/PaintClay.hpp"
#include "libslic3r/SurfaceEffects.hpp"

#include <atomic>
#include <chrono>
#include <memory>

namespace Slic3r::GUI {

class GLMmSegmentationGizmo3DScene
{
public:
    GLMmSegmentationGizmo3DScene() = delete;

    explicit GLMmSegmentationGizmo3DScene(size_t triangle_indices_buffers_count)
    {
    }

    virtual ~GLMmSegmentationGizmo3DScene() { release_geometry(); }

    [[nodiscard]] inline bool has_VBOs(size_t triangle_indices_idx) const
    {
        assert(triangle_indices_idx < this->triangle_patches.size());
        return this->triangle_indices_VBO_ids[triangle_indices_idx] != 0;
    }

    // Release the geometry data, release OpenGL VBOs.
    void release_geometry();
    // Finalize the initialization of the geometry, upload the geometry to OpenGL VBO objects
    // and possibly releasing it if it has been loaded into the VBOs.
    void finalize_vertices();
    // Finalize the initialization of the indices, upload the indices to OpenGL VBO objects
    // and possibly releasing it if it has been loaded into the VBOs.
    void finalize_triangle_indices();

    void clear()
    {
        this->vertices.clear();
        // BBS
        this->triangle_indices_VBO_ids.clear();
        this->triangle_indices_sizes.clear();

        for (TrianglePatch& patch : this->triangle_patches)
            patch.triangle_indices.clear();
        this->triangle_patches.clear();
    }

    void render(size_t triangle_indices_idx) const;

    std::vector<float>            vertices;
    //std::vector<std::vector<int>> triangle_indices;

    // BBS
    std::vector<TrianglePatch>    triangle_patches;

    // When the triangle indices are loaded into the graphics card as Vertex Buffer Objects,
    // the above mentioned std::vectors are cleared and the following variables keep their original length.
    std::vector<size_t> triangle_indices_sizes;

    // IDs of the Vertex Array Objects, into which the geometry has been loaded.
    // Zero if the VBOs are not sent to GPU yet.
    unsigned int              vertices_VBO_id{0};
    std::vector<unsigned int> triangle_indices_VBO_ids;
};

class GLGizmoMmuSegmentation : public GLGizmoPainterBase
{
public:
    GLGizmoMmuSegmentation(GLCanvas3D& parent, const std::string& icon_filename, unsigned int sprite_id);
    ~GLGizmoMmuSegmentation() override = default;

    void render_painter_gizmo() override;

    void data_changed(bool is_serializing) override;

    // Keep this in sync with the shared triangle-selector state range.
    static const constexpr size_t EXTRUDERS_LIMIT = static_cast<size_t>(EnforcerBlockerType::ExtruderMax);

    const float get_cursor_radius_min() const override { return CursorRadiusMin; }

    // BBS
    bool on_number_key_down(int number);
    bool on_key_down_select_tool_type(int keyCode);

protected:
    // BBS
    ColorRGBA get_cursor_hover_color() const override;
    void on_set_state() override;

    EnforcerBlockerType get_left_button_state_type() const override
    {
        if (m_selected_extruder_idx < m_display_filament_ids.size())
            return EnforcerBlockerType(m_display_filament_ids[m_selected_extruder_idx]);
        return EnforcerBlockerType::Extruder1;
    }
    EnforcerBlockerType get_right_button_state_type() const override { return EnforcerBlockerType(-1); }

    void on_render_input_window(float x, float y, float bottom_limit) override;
    std::string on_get_name() const override;
    void show_tooltip_information(float caption_max, float x, float y);
    bool on_is_selectable() const override;
    bool on_is_activable() const override;

    wxString handle_snapshot_action_name(bool shift_down, Button button_down) const override;
    // NEOTKO_PAINTERPRO_TAG — Painter Pro Mode F5: shape mask preview fill in the selected filament colour.
    ColorRGBA get_shape_fill_color() const override;
    // NEOTKO_SVGDECAL_TAG — F2: colour of a filament id, and the filament closest to an SVG colour.
    ColorRGBA get_state_color(int state) const override;
    int       svg_default_state(uint32_t rgb) const override;

    std::string get_gizmo_entering_text() const override { return "Entering color painting"; }
    std::string get_gizmo_leaving_text() const override { return "Leaving color painting"; }
    std::string get_action_snapshot_name() const override { return "Color painting editing"; }

    // BBS
    size_t                            m_selected_extruder_idx = 0;
    std::vector<ColorRGBA>            m_extruders_colors;
    std::vector<unsigned int>         m_display_filament_ids;
    std::vector<int>                  m_volumes_extruder_idxs;

    // BBS
    wchar_t                           m_current_tool = 0;
    bool                              m_detect_geometry_edge = true;
    
    // Filament remap feature
    std::vector<size_t>               m_extruder_remap;      // index → target extruder index
    bool                              m_show_filament_remap_ui = false;

    // Minimal context for gradient rendering; only physical_colors is used
    MixedFilamentDisplayContext       m_mixed_display_context;

    // NEOTKO_PAINTERPRO_TAG — Painter Pro Mode F4, Sesion A/B: rectangle/polygon mask toggles.
    // Mutually exclusive (like the existing Vertical/Horizontal checkboxes below). Override
    // m_tool_type regardless of which toolbar icon is selected (mirrors how F1/F2/F3 live as Pro
    // Mode toggles rather than new toolbar buttons - a new toolbar icon needs a new glyph in the
    // ImGui icon font, out of scope here).
    bool                              m_rectangle_mask_active = false;
    bool                              m_polygon_mask_active   = false;
    // NEOTKO_PAINTERPRO_TAG — when true, "Extra walls" / "Surface depth" edit the per-color
    // override of the currently selected paint color instead of the global value.
    bool                              m_per_color_values      = false;
    const ModelObject                *m_per_color_mo          = nullptr; // object the checkbox was last derived for

    static const constexpr float      CursorRadiusMin = 0.1f; // cannot be zero

private:
    bool on_init() override;

    // BBS. remove const.
    void update_model_object() override;
    //BBS: add logic to distinguish the first_time_update and later_update
    void update_from_model_object(bool first_update = false) override;
    void tool_changed(wchar_t old_tool, wchar_t new_tool);

    void on_opening() override;
    void on_shutdown() override;
    PainterGizmoType get_painter_type() const override;

    void init_model_triangle_selectors();

    // BBS
    void update_triangle_selectors_colors();
    void init_extruders_data();
    void init_extruders_data(const std::vector<ColorRGBA> &extruder_colors);
    
    // Filament remapping methods
    void remap_filament_assignments();
    void render_filament_remap_ui(float window_width, float max_tooltip_width);

    // NEOTKO_PAINTERPRO_TAG — Pro Mode section: brush precision (F3), paint-perimeters-only
    // (F1), extra walls on painted regions (F2), rectangle/polygon masks (F4).
    // See docs/FUTURE/PAINTER_PROMODE_PLAN.md.
    void render_pro_mode_section(float sliders_left_width, float sliders_width, float slider_icon_width);
    // NEOTKO_SVGDECAL_TAG — the panel has two modes. Brush: Orca's tools (brushes, fill, height
    // range) and the rectangle mask. Vector: shapes drawn on screen and SVG decals. Keys B / V.
    // NEOTKO_CLAY_TAG — 2_50: third mode, Clay. Decals raised over the surface as parts of their own.
    // NEOTKO_VECTORBRUSH_TAG — 2_50: VectorBrush, free-hand strokes saved as decals (edited in Vector).
    enum class PaintMode { Brush, Vector, Clay, VectorBrush, Effects };
    PaintMode m_paint_mode     = PaintMode::Brush;
    bool shape_draw_needs_arming() const override { return m_paint_mode == PaintMode::Vector || m_paint_mode == PaintMode::Clay || m_paint_mode == PaintMode::Effects; }
    // NEOTKO_SURFACE_TAG — Surface Effects (2_51): an effect on the mesh inside a Surface shape.
    void  render_effects_panel();
    bool  effects_apply(bool preview = false);
    SurfaceEffects::Params fx_params() const;   // the panel's settings (no frame, no image)
    std::string            fx_signature() const; // changes whenever anything that shapes the result changes
    // 20-nov: Wrap, the live grey on the zone and Preview (a coarse Apply drawn over the model, nothing changed)
    int   m_fx_wrap = 0;          // 0 Front, 1 All sides (triplanar)
    bool  m_fx_live = true;       // Show on zone
    std::string m_fx_live_sig;
    std::vector<std::array<Vec3f, 3>> m_fx_live_tris;   // object frame, the zone cut fine enough to show the texture
    std::vector<std::array<float, 3>> m_fx_live_grey;   // per corner, -1 = no texture there
    void  fx_build_live();
    std::unique_ptr<GLModel> m_fx_prev_model;
    std::string m_fx_prev_sig;
    size_t      m_fx_prev_tris = 0;
    void  fx_render_preview();
    // 20-nov: Apply runs in a thread (a 2 M triangle Round took 78 s with the app frozen); the panel shows
    // its progress and Cancel, and effects_finish() puts the result in when it is done.
    struct FxJob;
    std::shared_ptr<FxJob> m_fx_job;
    void  effects_finish();
    int   m_fx_decal    = -1;
    int   m_fx_kind     = 0;      // 0 Smooth, 1 Texture, 2 Rust, 3 Colorize (paint only)
    float m_fx_detail   = 0.2f;
    float m_fx_blend    = 1.0f;
    int   m_fx_strength = 10;
    bool  m_fx_keep     = true;
    float m_fx_depth    = 0.4f;
    float m_fx_size     = 20.f;
    float m_fx_angle    = 0.f;    // 20-nov, Rotate (degrees)
    bool  m_fx_tile     = true;
    bool  m_fx_invert   = false;
    float m_fx_rust_depth = 0.3f;
    float m_fx_pit        = 1.5f;
    float m_fx_amount     = 40.f;
    int   m_fx_seed       = 1;
    std::string m_fx_image_name;
    std::shared_ptr<std::vector<float>> m_fx_image;   // grey 0..1, row 0 at the top
    int   m_fx_image_w = 0, m_fx_image_h = 0;
    std::string m_fx_msg;
    bool  m_fx_clean      = true;    // 2_52, Texture and Rust: triangles cut along the drawing, no staircase
    bool  m_fx_round      = false;   // Detail by Butterfly subdivision (big facets turn into a curve)
    int   m_fx_source     = 0;       // Texture: 0 pattern, 1 image
    int   m_fx_pattern    = 12;      // SurfacePatterns index (Cobblestone)
    std::vector<std::shared_ptr<GLTexture>> m_fx_thumbs;   // one per pattern, made when the list first opens
    // NEOTKO_SURFACE_TAG (20-nov) — zone from the painting: a patch of one colour picked with a click, a box to trim it
    int   m_fx_zone       = 1;       // 0 Surface shape, 1 Painted
    bool  m_fx_pick_armed = false;
    bool  m_fx_pressing   = false, m_fx_boxing = false;
    Vec2d m_fx_press      = Vec2d::Zero(), m_fx_box_end = Vec2d::Zero();
    indexed_triangle_set m_fx_mask;            // the picked sub-facets, VOLUME frame of m_fx_mask_vol
    const ModelVolume   *m_fx_mask_vol = nullptr;
    int    m_fx_mask_state = -1;
    double m_fx_mask_area  = 0.;
    void fx_pick_patch(const Vec2d &mouse);
    void fx_trim_box(const Vec2d &a, const Vec2d &b);
    // 21-nov: Color Picker — which painted colour(s) the picked area has: (filament 1..N, 0 = unpainted/unknown, area mm2)
    std::vector<std::pair<int, double>> m_fx_colors;
    size_t m_fx_colors_for_n = 0;     // the mask the answer belongs to (triangle count + area), so a new pick hides it
    double m_fx_colors_for_a = -1.;
    void fx_color_picker();
    // 22-nov: refine the picked area with a temporary shape drawn on screen (freehand): keep what is inside it, or take it out
    int   m_fx_lasso_mode = 0;                 // 0 off, 1 Keep inside, 2 Remove inside
    bool  m_fx_lassoing   = false;
    std::vector<Vec2d> m_fx_lasso;             // screen points of the shape while it is drawn
    bool  m_fx_has_prev   = false;             // one level of Undo for the shape
    indexed_triangle_set m_fx_mask_prev;
    double m_fx_mask_prev_area = 0.;
    void fx_lasso_apply(bool keep_inside);
    void fx_lasso_undo();
    // NEOTKO_SURFACE_AREA_TAG (23-nov): Surface Areas saved with the object (ModelObject::paint_areas)
    int  m_fx_area_sel  = -1;          // the one loaded with Use (highlighted in the list)
    int  m_fx_area_edit = -1;          // the one being renamed
    char m_fx_area_name[128] = {};
    void render_surface_areas();
    void fx_area_save();
    void fx_area_use(int i);
    bool fx_colorize_start();                  // 24-nov: the Colorize effect (Apply), in a thread
    // NEOTKO_COLORIZE_GRADIENT_TAG (24-nov): Colorize as a gradient from filament A to B (real filaments only)
    int   m_fx_col_type   = 0;                 // 0 Solid, 1 Gradient
    int   m_fx_grad_a     = 1, m_fx_grad_b = 2;
    int   m_fx_grad_dir   = 0;                 // 0 Bottom to top, 1 Along the area, 2 Two points
    bool  m_fx_grad_flip  = false;
    Vec3d m_fx_grad_p0    = Vec3d::Zero(), m_fx_grad_p1 = Vec3d::Zero();   // Two points, object frame
    bool  m_fx_grad_has_pts = false;
    int   m_fx_grad_picking = 0;               // 1: next click = start, 2: next click = end
    float m_fx_grad_from  = 0.f, m_fx_grad_to = 1.f;   // where the change starts / ends along the axis (0..1)
    int   m_fx_grad_ease  = 0;                 // 0 Linear, 1 Ease in, 2 Ease out, 3 Ease in-out
    int   m_fx_grad_blend = 0;                 // 0 Bands, 1 Dots
    float m_fx_grad_cell  = 0.6f;              // mm: band period / dot size
    bool  fx_grad_axis(Vec3d &a, Vec3d &b) const;   // the gradient's start and end, object frame
    void  render_gradient_ui();
    void fx_colorize_finish(FxJob &job);
    void fx_areas_follow_apply(ModelObject &mo, const ModelVolume &old_part, const indexed_triangle_set &zone,
                               const indexed_triangle_set &fresh);
    const ModelVolume *fx_part(int part) const;   // the object's model part by its index among model parts
    const ModelVolume *fx_area_on_part(const PaintSurfaceArea &a, indexed_triangle_set &out, int *part_idx) const;
    void fx_clear_mask() { m_fx_mask = {}; m_fx_mask_vol = nullptr; m_fx_mask_area = 0.; m_fx_colors.clear(); m_fx_has_prev = false; m_fx_mask_prev = {}; m_fx_area_sel = -1; }
    bool fx_mask_valid() const;
    void fx_draw_mask();
public:
    bool gizmo_event(SLAGizmoEventType action, const Vec2d &mouse_position, bool shift_down, bool alt_down, bool control_down) override;
private:
    bool m_show_decals_in_brush = false;
    bool vector_brush_on() const override { return m_paint_mode == PaintMode::VectorBrush; }
    void render_vector_brush_panel();
    void render_surface_controls();   // NEOTKO_SURFACE_TAG — Draw on surface / Wrap: width, status, Finish / Cancel
    std::string m_vb_wrap_msg;        // why Wrap could not be picked
    int  selected_decal_index() const override { return m_selected_decal; }
    PaintDecal m_decal_ts_start;          // F4b: the decal when a Turn / Size slider was grabbed
    float      m_decal_turn_ui = 0.f;     // relative to that start, reset on release
    float      m_decal_size_ui = 100.f;
    bool show_decal_cards_while_brushing() const override { return (m_paint_mode == PaintMode::Brush && m_show_decals_in_brush) || m_paint_mode == PaintMode::VectorBrush; }
    int       m_selected_decal = -1;   // decal row picked in the Vector panel's layer list
    // 2b (3-nov): Shift + click picks more rows; Merge joins them into the topmost one.
    std::vector<int> m_decal_multi;
    std::string      m_decal_merge_msg;
    void decal_merge();
    float     m_colour_row_w   = 0.f;  // measured width of one SVG colour row (0 until drawn once)
    void set_paint_mode(PaintMode mode);
    void render_rectangle_mask_option();
    void render_vector_panel();
    // NEOTKO_CLAY_TAG — Clay panel: the decals with their Clay settings, Build / Remove.
    void render_clay_panel();
    void render_decal_layers(bool clay);   // NEOTKO_PAINTERUX_TAG
    void render_decal_overlay();           // NEOTKO_PAINTERUX_TAG
    // Builds (or rebuilds) the Clay parts of decal idx: removes its old ones, bakes, adds the new
    // ones as normal parts, and paints the decal under them when paint_under. Returns the parts added.
    // Build runs on a worker thread (clay_build starts it, clay_poll finishes it on the GUI thread):
    // the panel shows progress and Cancel instead of freezing for seconds.
    struct ClayJob {
        std::atomic<bool>           cancel { false };
        std::atomic<bool>           finished { false };
        std::atomic<int>            done { 0 }, total { 0 };
        std::vector<PaintClayPiece> pieces;   // written by the worker, read after `finished`
    };
    std::shared_ptr<ClayJob> m_clay_job;
    size_t                   m_clay_job_decal = 0;
    std::string              m_clay_job_name;   // decal name when started: the decal must still be there
    ObjectID                 m_clay_job_object;
    std::chrono::steady_clock::time_point m_clay_job_start;
    bool                     m_clay_job_rebuild = false;
    bool                     m_clay_show_decal    = false;   // Clay's own "Show decal"
    bool                     m_clay_saved_preview = true;    // Vector's "Preview colours" while in Clay
    // Decals with Clay parts are watched: moved or edited (in Vector, by undo...) = rebuilt once the
    // mouse is let go. Key = the decal without its Clay settings (those rebuild from the panel).
    std::map<std::string, PaintDecal> m_clay_watch;
    std::vector<std::string>          m_clay_queue;   // Rebuild all: decal names still to build, one job at a time
    // X-ray of the engrave parts (negative Clay volumes): red, see-through, drawn over the object so the
    // hole they will cut is seen inside it. The painter draws none of the object's other volumes.
    // The model behind a pointer: a moved-from GLModel frees the GPU buffers the moved-to one still
    // draws from (30-oct: crash in glDrawElements the frame after opening the painter).
    struct ClayXray { ObjectID volume; size_t tris = 0; std::unique_ptr<GLModel> model; };
    std::vector<ClayXray> m_clay_xray;
    bool                  m_clay_xray_on = true;
    bool                  m_clay_arrow_on = true;   // NEOTKO_PAINTERUX_TAG
    bool                  m_clay_repair   = false;  // option (off): voxel-rebuild each part after Build: no self-crossings left for the slicer
    void                  render_clay_xray();
    ObjectID                          m_clay_watch_object;
    void clay_watch_decals();
    void clay_build(size_t idx);
    void clay_cancel();
    void clay_poll();
    int  clay_finish(size_t idx, const std::vector<PaintClayPiece> &pieces);
    int  clay_remove_parts(size_t idx);   // removes the Clay parts of decal idx; returns how many
    int  clay_detach_parts(size_t idx);   // they become normal parts: Rebuild / Remove leave them alone
    bool clay_apply_engrave(size_t idx);  // cuts the engrave part out of the object (keeps the painting) and deletes it
    std::string m_clay_status;
    std::string m_clay_warning;   // folded faces of the last build
    // Groups of the decal shown in Clay, kept while its SVG / zones / parts do not change (parsing every frame is slow).
    std::string      m_clay_groups_key;
    PaintDecalGroups m_clay_groups;
    // One SVG colour row: its colour, the filament it paints with (combo) and its eye.
    // Returns true when the filament or the eye changed.
    bool render_svg_colour_row(int id, uint32_t rgb, bool grad, int &state, bool &hidden);
    // NEOTKO_SVGDECAL_TAG — parts of the SVG on screen: pick on the canvas, the selection's filament
    // and eye, and the list. True when the paint groups changed (masks to rebuild).
    bool render_svg_parts();
    void render_mirror_centre_controls();
    // Filament combo with a first entry "Colour" (state -1 = follow the colour of the part).
    bool render_part_filament_combo(const char *id, int &state);
    int  m_svg_parts_filter = 0;   // list shows: 0 = changed and selected, 1 = all

    // NEOTKO_PROFILE_TAG_START — s235 F5b: el sandwich VISIBLE dentro del gizmo de MMU.
    // docs/FUTURE/MMU_SANDWICH_COEXISTENCE_PLAN.md §3 F5b. El bloqueo que documentaba el plan
    // (GLCanvas3D apaga el GLVolume con `is_active=false` cuando el gizmo es MmSegmentation,
    // así que el preview de s233 que vive en GLVolume::render no se dibuja) NO se toca: en vez
    // de reencender el volumen — que además reintroduciría la malla que el gizmo ya dibuja —
    // el propio gizmo dibuja el preview, con el MISMO patrón que GLGizmoColorStitchPainter::
    // render_marked_paint(): TriangleSelectorPatch + mm_gouraud. Eso resuelve de paso el
    // riesgo (1) del plan (¿qué shader dibuja?): mm_gouraud es donde nacieron las uniforms
    // u_weave_*, así que el tejido se ve sin portar nada. El picking (riesgo 2) no se toca:
    // esto sólo vive en el render.
    void rebuild_sandwich_preview_if_dirty();
    bool render_sandwich_preview();          // devuelve true si dibujó algo
    std::vector<std::unique_ptr<TriangleSelectorPatch>> m_sw_preview_sel;
    uint64_t m_sw_paint_key   = 0;           // ColorStitchPaintPreview::overlap_key del objeto
    uint64_t m_sw_color_key   = 0;           // ...::context_key (color/TD/perfiles)
    int      m_sw_built_oid    = -2;         // objeto para el que se construyó (-2 = nada)
    bool     m_sw_show         = true;       // toggle de UI (app_config neotko_mmu_show_sandwich)

    // s235 F5a — el aviso inverso al de s234: DENTRO de lo pintado de sandwich hay una zona
    // que no llevará efecto porque ahí manda el MMU.
    void render_coexist_warning();
    ColorStitchPaintPreview::CoexistOverlap m_coexist{};
    uint64_t m_coexist_key    = 0;
    int      m_coexist_oid    = -2;
    // NEOTKO_PROFILE_TAG_END

    // This map holds all translated description texts, so they can be easily referenced during layout calculations
    // etc. When language changes, GUI is recreated and this class constructed again, so the change takes effect.
    std::map<std::string, wxString> m_desc;
};

} // namespace Slic3r


#endif // slic3r_GLGizmoMmuSegmentation_hpp_
