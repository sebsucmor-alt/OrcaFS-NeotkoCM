#include "libslic3r/ColorSci/DepthStack.hpp"   // 10-nov-2026: km_medium, el material único
#include "libslic3r/ColorSci/ColorPack.hpp"    // 15-nov-2026: un solo modelo (la Lupa usa el material del maestro)
#include "libslic3r/libslic3r.h"
#include "GCodeViewer.hpp"

#include "libslic3r/BuildVolume.hpp"
#include "libslic3r/ClipperUtils.hpp"
#include "libslic3r/Print.hpp"
#include "libslic3r/Geometry.hpp"
#include "libslic3r/Model.hpp"
#include "libslic3r/Utils.hpp"
#include "libslic3r/LocalesUtils.hpp"
#include "libslic3r/PresetBundle.hpp"
//BBS: add convex hull logic for toolpath check
#include "libslic3r/Geometry/ConvexHull.hpp"
#include "libslic3r/ColorStitch.hpp" // NEOTKO_REALCOLOR_TAG — NeoDebug REALCOLOR channel (NEOTKO_LOG macro)

#include "GUI_App.hpp"
#include "MainFrame.hpp"
#include "Plater.hpp"
#include "Camera.hpp"
#include "I18N.hpp"
#include "GUI_Utils.hpp"
#include "GUI.hpp"
#include "GLCanvas3D.hpp"
#include "GLShader.hpp" // NEOTKO_SMOOTHNORMALS_TAG s229 — shading_tuning() for the shells_lit overrides
#include "PhotoMode.hpp" // NEOTKO_PHOTOMODE_TAG s242 — photo_mode() aims the shells_lit key light
#include "GLToolbar.hpp"
#include "GUI_Preview.hpp"
#include "libslic3r/Print.hpp"
#include "libslic3r/Layer.hpp"
#include "Widgets/ProgressDialog.hpp"

#include <imgui/imgui_internal.h>
#include <nlohmann/json.hpp> // NEOTKO_GCODE_REPROCESSOR — rule list editor panel

#include <GL/glew.h>
#include <boost/log/trivial.hpp>
#include <boost/algorithm/string/split.hpp>
#include <boost/nowide/cstdio.hpp>
#include <boost/nowide/fstream.hpp>
#include <wx/progdlg.h>
#include <wx/numformatter.h>

#include <array>
#include <algorithm>
#include <chrono>
#include <cstdio>     // NEOTKO_REALCOLOR_TAG s253 — snprintf de los rótulos de los paneles
#include <functional> // NEOTKO_REALCOLOR_TAG s253 — std::function del helper labelled() del panel
#include <cmath>   // NEOTKO_PHOTOMODE_TAG s253 — atan2/asin/cos/sin de los sliders de dirección de luz
#include <map>     // NEOTKO_REALCOLOR_TAG s251 — resumen por role del volcado de medida del eje
#include <sstream> // NEOTKO_REALCOLOR_TAG s251 — idem

namespace Slic3r {
namespace GUI {

// NEOTKO_REALCOLOR_TAG s251 (Fase 0 del brillo anisótropo): declaración adelantada. La definición
// vive abajo, junto a realcolor_swell_mm() y realcolor_surface_finish(), porque los tres son la
// misma familia (resolver por-path lo que el shader consume por sub-draw) y separarlos sólo para
// contentar al orden de declaración haría el fichero peor de leer. Pero load_toolpaths() —muy por
// encima de ellos— la necesita para el volcado de medida, de ahí este prototipo.
static std::array<float, 3> realcolor_bead_axis(const Vec3f& acc);

//BBS translation of EViewType
//const std::string EViewType_Map[(int) GCodeViewer::EViewType::Count] = {
//        _u8L("Line Type"),
//        _u8L("Layer Height"),
//        _u8L("Line Width"),
//        _u8L("Speed"),
//        _u8L("Fan Speed"),
//        _u8L("Temperature"),
//        _u8L("Flow"),
//        _u8L("Tool"),
//        _u8L("Filament")
//    };

static std::string get_view_type_string(GCodeViewer::EViewType view_type)
{
    if (view_type == GCodeViewer::EViewType::FeatureType)
        return _u8L("Line Type");
    else if (view_type == GCodeViewer::EViewType::Height)
        return _u8L("Layer Height");
    else if (view_type == GCodeViewer::EViewType::Width)
        return _u8L("Line Width");
    else if (view_type == GCodeViewer::EViewType::Feedrate)
        return _u8L("Speed");
    else if (view_type == GCodeViewer::EViewType::FanSpeed)
        return _u8L("Fan Speed");
    else if (view_type == GCodeViewer::EViewType::Temperature)
        return _u8L("Temperature");
    else if (view_type == GCodeViewer::EViewType::VolumetricRate)
        return _u8L("Flow");
    else if (view_type == GCodeViewer::EViewType::Tool)
        return _u8L("Tool");
    else if (view_type == GCodeViewer::EViewType::ColorPrint)
        return _u8L("Filament");
    else if (view_type == GCodeViewer::EViewType::LayerTime)
        return _u8L("Layer Time");
else if (view_type == GCodeViewer::EViewType::LayerTimeLog)
        return _u8L("Layer Time (log)");
    else if (view_type == GCodeViewer::EViewType::RealColor)
        return _u8L("RealColor");
    else if (view_type == GCodeViewer::EViewType::GCodeReprocessor)
        return _u8L("Gcode Reprocessor");
    return "";
}

// NEOTKO_REALCOLOR_TAG: capability probe for the RealColor pipeline (depth-peel MRT +
// float-texture accumulation). Originally gated on is_gl_version_greater_or_equal_to(3, 1)
// because the shaders were GLSL 140 with layout(location=N) outputs — but on macOS the
// wxGLCanvas is created without requesting a Core Profile (OpenGLManager::create_wxglcanvas
// has no WX_GL_CORE_PROFILE/WX_GL_MAJOR_VERSION in its attribList), so macOS silently hands
// back the Legacy/Compatibility profile, capped at GL_VERSION "2.1" regardless of GPU — even
// on modern Apple Silicon (confirmed via this probe: "2.1 Metal - 90.5"). That made the old
// gate always false on Mac. Fix: the 110/ shader variants use gl_FragData[N] (core GLSL 1.10,
// no layout-location needed) for MRT, so the real requirement is just FBO + float-texture
// support, which the legacy profile exposes as ARB/EXT extensions independently of the
// capped version string. See docs/WIP/REALCOLOR_VIEW/06_MILESTONES_RISKS.md and
// GLShadersManager.cpp for the shader-loading side of this same change.
static bool realcolor_gpu_supported()
{
    const bool fbo_ok = OpenGLManager::are_framebuffers_supported();
    const bool float_tex_ok = GLEW_ARB_texture_float != 0;
    const bool supported = fbo_ok && float_tex_ok;

    NEOTKO_LOG(REALCOLOR, "capability probe: gl_version=\""
        << wxGetApp().get_opengl_manager().get_gl_info().get_version()
        << "\" glsl_version=\"" << wxGetApp().get_opengl_manager().get_gl_info().get_glsl_version()
        << "\" framebuffers_type=" << static_cast<int>(OpenGLManager::get_framebuffers_type())
        << " fbo_ok=" << fbo_ok
        << " GLEW_ARB_texture_float=" << float_tex_ok
        << " => realcolor_supported=" << supported);

    return supported;
}

static unsigned char buffer_id(EMoveType type) {
    return static_cast<unsigned char>(type) - static_cast<unsigned char>(EMoveType::Retract);
}

static EMoveType buffer_type(unsigned char id) {
    return static_cast<EMoveType>(static_cast<unsigned char>(EMoveType::Retract) + id);
}

// Round to a bin with minimum two digits resolution.
// Equivalent to conversion to string with sprintf(buf, "%.2g", value) and conversion back to float, but faster.
static float round_to_bin(const float value)
{
//    assert(value > 0);
    constexpr float const scale    [5] = { 100.f,  1000.f,  10000.f,  100000.f,  1000000.f };
    constexpr float const invscale [5] = { 0.01f,  0.001f,  0.0001f,  0.00001f,  0.000001f };
    constexpr float const threshold[5] = { 0.095f, 0.0095f, 0.00095f, 0.000095f, 0.0000095f };
    // Scaling factor, pointer to the tables above.
    int                   i            = 0;
    // While the scaling factor is not yet large enough to get two integer digits after scaling and rounding:
    for (; value < threshold[i] && i < 4; ++ i) ;
    return std::round(value * scale[i]) * invscale[i];
}

// Find an index of a value in a sorted vector, which is in <z-eps, z+eps>.
// Returns -1 if there is no such member.
static int find_close_layer_idx(const std::vector<double> &zs, double &z, double eps)
{
    if (zs.empty()) return -1;
    auto it_h = std::lower_bound(zs.begin(), zs.end(), z);
    if (it_h == zs.end()) {
        auto it_l = it_h;
        --it_l;
        if (z - *it_l < eps) return int(zs.size() - 1);
    } else if (it_h == zs.begin()) {
        if (*it_h - z < eps) return 0;
    } else {
        auto it_l = it_h;
        --it_l;
        double dist_l = z - *it_l;
        double dist_h = *it_h - z;
        if (std::min(dist_l, dist_h) < eps) { return (dist_l < dist_h) ? int(it_l - zs.begin()) : int(it_h - zs.begin()); }
    }
    return -1;
}

void GCodeViewer::VBuffer::reset()
{
    // release gpu memory
    if (!vbos.empty()) {
        glsafe(::glDeleteBuffers(static_cast<GLsizei>(vbos.size()), static_cast<const GLuint*>(vbos.data())));
        vbos.clear();
    }
    sizes.clear();
    count = 0;
}

void GCodeViewer::InstanceVBuffer::Ranges::reset()
{
    for (Range& range : ranges) {
        // release gpu memory
        if (range.vbo > 0)
            glsafe(::glDeleteBuffers(1, &range.vbo));
    }

    ranges.clear();
}

void GCodeViewer::InstanceVBuffer::reset()
{
    s_ids.clear();
    s_ids.shrink_to_fit();
    buffer.clear();
    buffer.shrink_to_fit();
    render_ranges.reset();
}

void GCodeViewer::IBuffer::reset()
{
    // release gpu memory
    if (ibo > 0) {
        glsafe(::glDeleteBuffers(1, &ibo));
        ibo = 0;
    }

    vbo = 0;
    count = 0;
}

bool GCodeViewer::Path::matches(const GCodeProcessorResult::MoveVertex& move) const
{
    auto matches_percent = [](float value1, float value2, float max_percent) {
        return std::abs(value2 - value1) / value1 <= max_percent;
    };

    switch (move.type)
    {
    case EMoveType::Tool_change:
    case EMoveType::Color_change:
    case EMoveType::Pause_Print:
    case EMoveType::Custom_GCode:
    case EMoveType::Retract:
    case EMoveType::Unretract:
    case EMoveType::Seam:
    case EMoveType::Extrude: {
        // use rounding to reduce the number of generated paths
        return type == move.type && extruder_id == move.extruder_id && cp_color_id == move.cp_color_id && role == move.extrusion_role &&
            move.position.z() <= sub_paths.front().first.position.z() && feedrate == move.feedrate && fan_speed == move.fan_speed &&
            height == round_to_bin(move.height) && width == round_to_bin(move.width) &&
            matches_percent(volumetric_rate, move.volumetric_rate(), 0.05f) && layer_time == move.layer_duration;
    }
    case EMoveType::Travel: {
        return type == move.type && feedrate == move.feedrate && extruder_id == move.extruder_id && cp_color_id == move.cp_color_id;
    }
    default: { return false; }
    }
}

void GCodeViewer::TBuffer::Model::reset()
{
    instances.reset();
}

void GCodeViewer::TBuffer::reset()
{
    vertices.reset();
    for (IBuffer& buffer : indices) {
        buffer.reset();
    }

    indices.clear();
    paths.clear();
    render_paths.clear();
    model.reset();
}

void GCodeViewer::TBuffer::add_path(const GCodeProcessorResult::MoveVertex& move, unsigned int b_id, size_t i_id, size_t s_id)
{
    Path::Endpoint endpoint = { b_id, i_id, s_id, move.position };
    // use rounding to reduce the number of generated paths
    paths.push_back({ move.type, move.extrusion_role, move.delta_extruder,
        round_to_bin(move.height), round_to_bin(move.width),
        move.feedrate, move.fan_speed, move.temperature,
        move.volumetric_rate(), move.layer_duration, move.extruder_id, move.cp_color_id, { { endpoint, endpoint } } });
}

ColorRGBA GCodeViewer::Extrusions::Range::get_color_at(float value) const
{
    // Input value scaled to the colors range
    const float step = step_size();
    float _min = min;
    if(log_scale) {
        value = std::log(value);
        _min = std::log(min);
    }
    const float global_t = (step != 0.0f) ? std::max(0.0f, value - _min) / step : 0.0f; // lower limit of 0.0f

    const size_t color_max_idx = Range_Colors.size() - 1;

    // Compute the two colors just below (low) and above (high) the input value
    const size_t color_low_idx = std::clamp<size_t>(static_cast<size_t>(global_t), 0, color_max_idx);
    const size_t color_high_idx = std::clamp<size_t>(color_low_idx + 1, 0, color_max_idx);

    // Interpolate between the low and high colors to find exactly which color the input value should get
    return lerp(Range_Colors[color_low_idx], Range_Colors[color_high_idx], global_t - static_cast<float>(color_low_idx));
}

float GCodeViewer::Extrusions::Range::step_size() const {
if (log_scale)
    {
        float min_range = min;
        if (min_range == 0)
            min_range = 0.001f;
        return (std::log(max / min_range) / (static_cast<float>(Range_Colors.size()) - 1.0f));
    } else
    return (max - min) / (static_cast<float>(Range_Colors.size()) - 1.0f);
}

float GCodeViewer::Extrusions::Range::get_value_at_step(int step) const {
    if (!log_scale)
        return min + static_cast<float>(step) * step_size();
    else
    return std::exp(std::log(min) + static_cast<float>(step) * step_size());
    
}
GCodeViewer::SequentialRangeCap::~SequentialRangeCap() {
    if (ibo > 0)
        glsafe(::glDeleteBuffers(1, &ibo));
}

void GCodeViewer::SequentialRangeCap::reset() {
    if (ibo > 0)
        glsafe(::glDeleteBuffers(1, &ibo));

    buffer = nullptr;
    ibo = 0;
    vbo = 0;
    color = { 0.0f, 0.0f, 0.0f, 1.0f };
}

void GCodeViewer::SequentialView::Marker::init(std::string filename)
{
    if (filename.empty()) {
        m_model.init_from(stilized_arrow(16, 1.5f, 3.0f, 0.8f, 3.0f));
    } else {
        m_model.init_from_file(filename);
    }
    m_model.set_color({ 1.0f, 1.0f, 1.0f, 0.5f });
}

void GCodeViewer::SequentialView::Marker::set_world_position(const Vec3f& position)
{
    m_world_position = position;
    m_world_transform = (Geometry::assemble_transform((position + m_z_offset * Vec3f::UnitZ()).cast<double>()) * Geometry::assemble_transform(m_model.get_bounding_box().size().z() * Vec3d::UnitZ(), { M_PI, 0.0, 0.0 })).cast<float>();
}

void GCodeViewer::SequentialView::Marker::update_curr_move(const GCodeProcessorResult::MoveVertex move) {
    m_curr_move = move;
}

//BBS: GUI refactor: add canvas size from parameters
void GCodeViewer::SequentialView::Marker::render(int canvas_width, int canvas_height, const EViewType& view_type)
{
    if (!m_visible)
        return;

    GLShaderProgram* shader = wxGetApp().get_shader("gouraud_light");
    if (shader == nullptr)
        return;

    glsafe(::glEnable(GL_BLEND));
    glsafe(::glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA));

    shader->start_using();
    shader->set_uniform("emission_factor", 0.0f);

    const Camera& camera = wxGetApp().plater()->get_camera();
    const Transform3d& view_matrix = camera.get_view_matrix();
    const Transform3d model_matrix = m_world_transform.cast<double>();
    shader->set_uniform("view_model_matrix", view_matrix * model_matrix);
    shader->set_uniform("projection_matrix", camera.get_projection_matrix());
    const Matrix3d view_normal_matrix = view_matrix.matrix().block(0, 0, 3, 3) * model_matrix.matrix().block(0, 0, 3, 3).inverse().transpose();
    shader->set_uniform("view_normal_matrix", view_normal_matrix);

    m_model.render();

    shader->stop_using();

    glsafe(::glDisable(GL_BLEND));

    static float last_window_width = 0.0f;
    size_t text_line = 0;
    static size_t last_text_line = 0;
    const ImU32 text_name_clr = m_is_dark ? IM_COL32(255, 255, 255, 0.88 * 255) : IM_COL32(38, 46, 48, 255);
    const ImU32 text_value_clr = m_is_dark ? IM_COL32(255, 255, 255, 0.4 * 255) : IM_COL32(144, 144, 144, 255);

    ImGuiWrapper& imgui = *wxGetApp().imgui();
    //BBS: GUI refactor: add canvas size from parameters
    imgui.set_next_window_pos(0.5f * static_cast<float>(canvas_width), static_cast<float>(canvas_height), ImGuiCond_Always, 0.5f, 1.0f);
    imgui.push_toolbar_style(m_scale);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0, 4.0 * m_scale));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0 * m_scale, 6.0 * m_scale));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, text_name_clr);
    ImGui::PushStyleColor(ImGuiCol_Text, text_value_clr);
    imgui.begin(std::string("ExtruderPosition"), ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoTitleBar);
    ImGui::AlignTextToFramePadding();
    //BBS: minus the plate offset when show tool position
    PartPlateList& partplate_list = wxGetApp().plater()->get_partplate_list();
    PartPlate* plate = partplate_list.get_curr_plate();
    const Vec3f position = m_world_position + m_world_offset;
    std::string x = ImGui::ColorMarkerStart + std::string("X: ") + ImGui::ColorMarkerEnd;
    std::string y = ImGui::ColorMarkerStart + std::string("Y: ") + ImGui::ColorMarkerEnd;
    std::string z = ImGui::ColorMarkerStart + std::string("Z: ") + ImGui::ColorMarkerEnd;
    std::string height = ImGui::ColorMarkerStart + _u8L("Height: ") + ImGui::ColorMarkerEnd;
    std::string width = ImGui::ColorMarkerStart + _u8L("Width: ") + ImGui::ColorMarkerEnd;
    std::string speed = ImGui::ColorMarkerStart + _u8L("Speed: ") + ImGui::ColorMarkerEnd;
    std::string flow = ImGui::ColorMarkerStart + _u8L("Flow: ") + ImGui::ColorMarkerEnd;
    std::string layer_time = ImGui::ColorMarkerStart + _u8L("Layer Time: ") + ImGui::ColorMarkerEnd;
    std::string fanspeed = ImGui::ColorMarkerStart + _u8L("Fan: ") + ImGui::ColorMarkerEnd;
    std::string temperature = ImGui::ColorMarkerStart + _u8L("Temperature: ") + ImGui::ColorMarkerEnd;
    const float item_size = imgui.calc_text_size(std::string_view{"X: 000.000       "}).x;
    const float item_spacing = imgui.get_item_spacing().x;
    const float window_padding = ImGui::GetStyle().WindowPadding.x;

    char buf[1024];
     if (true)
    {
        float startx2 = window_padding + item_size + item_spacing;
        float startx3 = window_padding + 2*(item_size + item_spacing);
        sprintf(buf, "%s%.3f", x.c_str(), position.x() - plate->get_origin().x());
        ImGui::PushItemWidth(item_size);
        imgui.text(buf);

        ImGui::SameLine(startx2);
        sprintf(buf, "%s%.3f", y.c_str(), position.y() - plate->get_origin().y());
        ImGui::PushItemWidth(item_size);
        imgui.text(buf);

        ImGui::SameLine(startx3);
        sprintf(buf, "%s%.3f", z.c_str(), position.z());
        ImGui::PushItemWidth(item_size);
        imgui.text(buf);

        sprintf(buf, "%s%.0f", speed.c_str(), m_curr_move.feedrate);
        ImGui::PushItemWidth(item_size);
        imgui.text(buf);

        switch (view_type) {
        case EViewType::Height: {
            ImGui::SameLine(startx2);
            sprintf(buf, "%s%.2f", height.c_str(), m_curr_move.height);
            ImGui::PushItemWidth(item_size);
            imgui.text(buf);
            break;
        }
        case EViewType::Width: {
            ImGui::SameLine(startx2);
            sprintf(buf, "%s%.2f", width.c_str(), m_curr_move.width);
            ImGui::PushItemWidth(item_size);
            imgui.text(buf);
            break;
        }
        // case EViewType::Feedrate: {
        //     ImGui::SameLine(startx2);
        //     sprintf(buf, "%s%.0f", speed.c_str(), m_curr_move.feedrate);
        //     ImGui::PushItemWidth(item_size);
        //     imgui.text(buf);
        //     break;
        // }
        case EViewType::VolumetricRate: {
            if (m_curr_move.type != EMoveType::Extrude) break;
            ImGui::SameLine(startx2);
            sprintf(buf, "%s%.2f", flow.c_str(), m_curr_move.volumetric_rate());
            ImGui::PushItemWidth(item_size);
            imgui.text(buf);
            break;
        }
        case EViewType::FanSpeed: {
            ImGui::SameLine(startx2);
            sprintf(buf, "%s%.0f", fanspeed.c_str(), m_curr_move.fan_speed);
            ImGui::PushItemWidth(item_size);
            imgui.text(buf);
            break;
        }
        case EViewType::Temperature: {
            ImGui::SameLine(startx2);
            sprintf(buf, "%s%.0f", temperature.c_str(), m_curr_move.temperature);
            ImGui::PushItemWidth(item_size);
            imgui.text(buf);
            break;
        }
        case EViewType::LayerTime:
        case EViewType::LayerTimeLog: {
            ImGui::SameLine(startx2);
            sprintf(buf, "%s%.1f", layer_time.c_str(), m_curr_move.layer_duration);
            ImGui::PushItemWidth(item_size);
            imgui.text(buf);
            break;
        }
        default:
            break;
        }
        text_line = 2;
    }
    // else {
    //     sprintf(buf, "%s%.3f", x.c_str(), position.x() - plate->get_origin().x());
    //     imgui.text(buf);

    //     ImGui::SameLine();
    //     sprintf(buf, "%s%.3f", y.c_str(), position.y() - plate->get_origin().y());
    //     imgui.text(buf);

    //     ImGui::SameLine();
    //     sprintf(buf, "%s%.3f", z.c_str(), position.z());
    //     imgui.text(buf);

    //     text_line = 1;
    // }

    // force extra frame to automatically update window size
    float window_width = ImGui::GetWindowWidth();
    if (window_width != last_window_width || text_line != last_text_line) {
        last_window_width = window_width;
        last_text_line = text_line;
#if ENABLE_ENHANCED_IMGUI_SLIDER_FLOAT
        imgui.set_requires_extra_frame();
#else
        wxGetApp().plater()->get_current_canvas3D()->set_as_dirty();
        wxGetApp().plater()->get_current_canvas3D()->request_extra_frame();
#endif // ENABLE_ENHANCED_IMGUI_SLIDER_FLOAT
    }

    imgui.end();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
    imgui.pop_toolbar_style();
}

void GCodeViewer::SequentialView::GCodeWindow::load_gcode(const std::string& filename, const std::vector<size_t> &lines_ends)
{
    assert(! m_file.is_open());
    if (m_file.is_open())
        return;

    m_filename   = filename;
    m_lines_ends = lines_ends;

    m_selected_line_id = 0;
    m_last_lines_size = 0;

    try
    {
        m_file.open(boost::filesystem::path(m_filename));
        BOOST_LOG_TRIVIAL(info) << __FUNCTION__ << ": mapping file " << m_filename;
    }
    catch (...)
    {
        BOOST_LOG_TRIVIAL(error) << "Unable to map file " << m_filename << ". Cannot show G-code window.";
        reset();
    }
}

//BBS: GUI refactor: move to right
void GCodeViewer::SequentialView::GCodeWindow::render(float top, float bottom, float right, uint64_t curr_line_id) const
//void GCodeViewer::SequentialView::GCodeWindow::render(float top, float bottom, uint64_t curr_line_id) const
{
    // Orca: truncate long lines(>55 characters), add "..." at the end
    auto update_lines = [this](uint64_t start_id, uint64_t end_id) {
        std::vector<Line> ret;
        ret.reserve(end_id - start_id + 1);
        for (uint64_t id = start_id; id <= end_id; ++id) {
            // read line from file
            const size_t start        = id == 1 ? 0 : m_lines_ends[id - 2];
            const size_t original_len = m_lines_ends[id - 1] - start;
            const size_t len          = std::min(original_len, (size_t) 55);
            std::string  gline(m_file.data() + start, len);

            // If original line is longer than 55 characters, truncate and append "..."
            if (original_len > 55)
                gline = gline.substr(0, 52) + "...";

            std::string command, parameters, comment;
            // extract comment
            std::vector<std::string> tokens;
            boost::split(tokens, gline, boost::is_any_of(";"), boost::token_compress_on);
            command = tokens.front();
            if (tokens.size() > 1)
                comment = ";" + tokens.back();

            // extract gcode command and parameters
            if (!command.empty()) {
                boost::split(tokens, command, boost::is_any_of(" "), boost::token_compress_on);
                command = tokens.front();
                if (tokens.size() > 1) {
                    for (size_t i = 1; i < tokens.size(); ++i) {
                        parameters += " " + tokens[i];
                    }
                }
            }
            ret.push_back({command, parameters, comment});
        }
        return ret;
    };

    static const ImVec4 LINE_NUMBER_COLOR    = ImGuiWrapper::COL_ORANGE_LIGHT;
    static const ImVec4 SELECTION_RECT_COLOR = ImGuiWrapper::COL_ORANGE_DARK;
    static const ImVec4 COMMAND_COLOR        = {0.8f, 0.8f, 0.0f, 1.0f};
    static const ImVec4 PARAMETERS_COLOR     = { 1.0f, 1.0f, 1.0f, 1.0f };
    static const ImVec4 COMMENT_COLOR        = { 0.7f, 0.7f, 0.7f, 1.0f };

    if (!wxGetApp().show_gcode_window() || m_filename.empty() || m_lines_ends.empty() || curr_line_id == 0)
        return;

    // window height
    const float wnd_height = bottom - top;

    // number of visible lines
    const float text_height = ImGui::CalcTextSize("0").y;
    const ImGuiStyle& style = ImGui::GetStyle();
    const uint64_t lines_count = static_cast<uint64_t>((wnd_height - 2.0f * style.WindowPadding.y + style.ItemSpacing.y) / (text_height + style.ItemSpacing.y));

    if (lines_count == 0)
        return;

    // visible range
    const uint64_t half_lines_count = lines_count / 2;
    uint64_t start_id = (curr_line_id >= half_lines_count) ? curr_line_id - half_lines_count : 0;
    uint64_t end_id = start_id + lines_count - 1;
    if (end_id >= static_cast<uint64_t>(m_lines_ends.size())) {
        end_id = static_cast<uint64_t>(m_lines_ends.size()) - 1;
        start_id = end_id - lines_count + 1;
    }

    // updates list of lines to show, if needed
    if (m_selected_line_id != curr_line_id || m_last_lines_size != end_id - start_id + 1) {
        try
        {
            *const_cast<std::vector<Line>*>(&m_lines) = update_lines(start_id, end_id);
        }
        catch (...)
        {
            BOOST_LOG_TRIVIAL(error) << "Error while loading from file " << m_filename << ". Cannot show G-code window.";
            return;
        }
        *const_cast<uint64_t*>(&m_selected_line_id) = curr_line_id;
        *const_cast<size_t*>(&m_last_lines_size) = m_lines.size();
    }

    // line number's column width
    const float id_width = ImGui::CalcTextSize(std::to_string(end_id).c_str()).x;

    ImGuiWrapper& imgui = *wxGetApp().imgui();

    //BBS: GUI refactor: move to right
    //imgui.set_next_window_pos(0.0f, top, ImGuiCond_Always, 0.0f, 0.0f);
    imgui.set_next_window_pos(right, top + 6 * m_scale, ImGuiCond_Always, 1.0f, 0.0f); // ORCA add a small gap between legend and code viewer
    imgui.set_next_window_size(0.0f, wnd_height, ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f * m_scale); // ORCA add window rounding to modernize / match style
    ImGui::SetNextWindowBgAlpha(0.8f);
    imgui.begin(std::string("G-code"), ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove);

    // center the text in the window by pushing down the first line
    const float f_lines_count = static_cast<float>(lines_count);
    ImGui::SetCursorPosY(0.5f * (wnd_height - f_lines_count * text_height - (f_lines_count - 1.0f) * style.ItemSpacing.y));

    // render text lines
    for (uint64_t id = start_id; id <= end_id; ++id) {
        const Line& line = m_lines[id - start_id];

        // rect around the current selected line
        if (id == curr_line_id) {
            //BBS: GUI refactor: move to right
            const float pos_y = ImGui::GetCursorScreenPos().y;
            const float pos_x = ImGui::GetCursorScreenPos().x;
            const float half_ItemSpacing_y = 0.5f * style.ItemSpacing.y;
            const float half_ItemSpacing_x = 0.5f * style.ItemSpacing.x;
            //ImGui::GetWindowDrawList()->AddRect({ half_padding_x, pos_y - half_ItemSpacing_y },
            //    { ImGui::GetCurrentWindow()->Size.x - half_padding_x, pos_y + text_height + half_ItemSpacing_y },
            //    ImGui::GetColorU32(SELECTION_RECT_COLOR));
            ImGui::GetWindowDrawList()->AddRect({ pos_x - half_ItemSpacing_x, pos_y - half_ItemSpacing_y },
                { right - half_ItemSpacing_x, pos_y + text_height + half_ItemSpacing_y },
                ImGui::GetColorU32(SELECTION_RECT_COLOR));
        }

        // render line number
        const std::string id_str = std::to_string(id);
        // spacer to right align text
        ImGui::Dummy({ id_width - ImGui::CalcTextSize(id_str.c_str()).x, text_height });
        ImGui::SameLine(0.0f, 0.0f);
        ImGui::PushStyleColor(ImGuiCol_Text, LINE_NUMBER_COLOR);
        imgui.text(id_str);
        ImGui::PopStyleColor();

        if (!line.command.empty() || !line.comment.empty())
            ImGui::SameLine();

        // render command
        if (!line.command.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, COMMAND_COLOR);
            imgui.text(line.command);
            ImGui::PopStyleColor();
        }

        // render parameters
        if (!line.parameters.empty()) {
            ImGui::SameLine(0.0f, 0.0f);
            ImGui::PushStyleColor(ImGuiCol_Text, PARAMETERS_COLOR);
            imgui.text(line.parameters);
            ImGui::PopStyleColor();
        }

        // render comment
        if (!line.comment.empty()) {
            if (!line.command.empty())
                ImGui::SameLine(0.0f, 0.0f);
            ImGui::PushStyleColor(ImGuiCol_Text, COMMENT_COLOR);
            imgui.text(line.comment);
            ImGui::PopStyleColor();
        }
    }

    imgui.end();
    ImGui::PopStyleVar();
}

void GCodeViewer::SequentialView::GCodeWindow::stop_mapping_file()
{
    //BBS: add log to trace the gcode file issue
    if (m_file.is_open()) {
        m_file.close();
        BOOST_LOG_TRIVIAL(info) << __FUNCTION__ << ": finished mapping file " << m_filename;
    }
}
void GCodeViewer::SequentialView::render(const bool has_render_path, float legend_height, int canvas_width, int canvas_height, int right_margin, const EViewType& view_type)
{
    if (has_render_path && m_show_marker) {
        marker.set_world_position(current_position);
        marker.set_world_offset(current_offset);

        marker.render(canvas_width, canvas_height, view_type);
    }

    //float bottom = wxGetApp().plater()->get_current_canvas3D()->get_canvas_size().get_height();
    // BBS
#if 0
    if (wxGetApp().is_editor())
        bottom -= wxGetApp().plater()->get_view_toolbar().get_height();
#endif
    // NEOTKO: la ventana de gcode textual sigue al mismo extremo que el toolhead.
    if (has_render_path) {
        const size_t tracked = track_first ? current.first : current.last;
        gcode_window.render(legend_height + 2, std::max(10.f, (float)canvas_height - 40), (float)canvas_width - (float)right_margin, static_cast<uint64_t>(gcode_ids[tracked]));
    }
}

const std::vector<ColorRGBA> GCodeViewer::Extrusion_Role_Colors{ {
    { 0.90f, 0.70f, 0.70f, 1.0f },   // erNone
    { 1.00f, 0.90f, 0.30f, 1.0f },   // erPerimeter
    { 1.00f, 0.49f, 0.22f, 1.0f },   // erExternalPerimeter
    { 0.12f, 0.12f, 1.00f, 1.0f },   // erOverhangPerimeter
    { 0.69f, 0.19f, 0.16f, 1.0f },   // erInternalInfill
    { 0.59f, 0.33f, 0.80f, 1.0f },   // erSolidInfill
    { 0.94f, 0.55f, 0.20f, 1.0f },   // erPenultimateInfill  NEOTKO_MULTIPASS_TAG (warm orange, distinct from top)
    { 0.94f, 0.25f, 0.25f, 1.0f },   // erTopSolidInfill
    { 0.40f, 0.36f, 0.78f, 1.0f },   // erBottomSurface
    { 1.00f, 0.55f, 0.41f, 1.0f },   // erIroning
    { 0.30f, 0.40f, 0.63f, 1.0f },   // erBridgeInfill
    { 0.30f, 0.50f, 0.73f, 1.0f },   // erInternalBridgeInfill
    { 1.00f, 1.00f, 1.00f, 1.0f },   // erGapFill
    { 0.00f, 0.53f, 0.43f, 1.0f },   // erSkirt
    { 0.00f, 0.23f, 0.43f, 1.0f },   // erBrim
    { 0.00f, 1.00f, 0.00f, 1.0f },   // erSupportMaterial
    { 0.00f, 0.50f, 0.00f, 1.0f },   // erSupportMaterialInterface
    { 0.00f, 0.25f, 0.00f, 1.0f },   // erSupportTransition
    { 0.70f, 0.89f, 0.67f, 1.0f },   // erWipeTower
    { 0.37f, 0.82f, 0.58f, 1.0f }    // erCustom
}};

const std::vector<ColorRGBA> GCodeViewer::Options_Colors{ {
    { 0.803f, 0.135f, 0.839f, 1.0f },   // Retractions
    { 0.287f, 0.679f, 0.810f, 1.0f },   // Unretractions
    { 0.900f, 0.900f, 0.900f, 1.0f },   // Seams
    { 0.758f, 0.744f, 0.389f, 1.0f },   // ToolChanges
    { 0.856f, 0.582f, 0.546f, 1.0f },   // ColorChanges
    { 0.322f, 0.942f, 0.512f, 1.0f },   // PausePrints
    { 0.886f, 0.825f, 0.262f, 1.0f }    // CustomGCodes
}};

const std::vector<ColorRGBA> GCodeViewer::Travel_Colors{ {
    { 0.219f, 0.282f, 0.609f, 1.0f }, // Move
    { 0.112f, 0.422f, 0.103f, 1.0f }, // Extrude
    { 0.505f, 0.064f, 0.028f, 1.0f }  // Retract
}};

// Normal ranges
// blue to red
const std::vector<ColorRGBA> GCodeViewer::Range_Colors{ {
    decode_color_to_float_array("#0b2c7a"),  // bluish
    decode_color_to_float_array("#135985"),
    decode_color_to_float_array("#1c8891"),
    decode_color_to_float_array("#04d60f"),
    decode_color_to_float_array("#aaf200"),
    decode_color_to_float_array("#fcf903"),
    decode_color_to_float_array("#f5ce0a"),
    //decode_color_to_float_array("#e38820"),
    decode_color_to_float_array("#d16830"),
    decode_color_to_float_array("#c2523c"),
    decode_color_to_float_array("#942616")    // reddish
}};

const ColorRGBA GCodeViewer::Wipe_Color    = ColorRGBA::YELLOW();
const ColorRGBA GCodeViewer::Neutral_Color = ColorRGBA::DARK_GRAY();

GCodeViewer::GCodeViewer()
{
    m_moves_slider  = new IMSlider(0, 0, 0, 100, wxSL_HORIZONTAL);
    m_layers_slider = new IMSlider(0, 0, 0, 100, wxSL_VERTICAL);
    m_extrusions.reset_role_visibility_flags();

//    m_sequential_view.skip_invisible_moves = true;
}

GCodeViewer::~GCodeViewer()
{
    reset();
    // NEOTKO_REALCOLOR_TAG: FBOs/textures/quad VBO are canvas-sized persistent GL state, not
    // touched by reset() (which only clears gcode-result-derived data) — free them here.
    destroy_realcolor_fbos();
    // NEOTKO_REALCOLOR_TAG s166 (item 4): same idiom for the shells AO G-buffer.
    destroy_shells_ao_fbo();
    // NEOTKO_SHADOW_TAG s229 (Fase 2): same idiom for the directional shadow map.
    destroy_shadow_map_fbo();
    // NEOTKO_REALCOLOR_TAG s214 (PBR item 3): same idiom for the procedural env textures.
    destroy_realcolor_env_textures();
    destroy_photo_env_textures();   // NEOTKO_PHOTOMODE_TAG s242
    if (m_moves_slider) {
        delete m_moves_slider;
        m_moves_slider = nullptr;
    }
    if (m_layers_slider) {
        delete m_layers_slider;
        m_layers_slider = nullptr;
    }
}

void GCodeViewer::init(ConfigOptionMode mode, PresetBundle* preset_bundle)
{
    if (m_gl_data_initialized)
        return;

    BOOST_LOG_TRIVIAL(info) << __FUNCTION__ << boost::format(": enter, m_buffers.size=%1%")
        %m_buffers.size();
    // initializes opengl data of TBuffers
    for (size_t i = 0; i < m_buffers.size(); ++i) {
        TBuffer& buffer = m_buffers[i];
        EMoveType type = buffer_type(i);
        switch (type)
        {
        default: { break; }
        case EMoveType::Tool_change:
        case EMoveType::Color_change:
        case EMoveType::Pause_Print:
        case EMoveType::Custom_GCode:
        case EMoveType::Retract:
        case EMoveType::Unretract:
        case EMoveType::Seam: {
//            if (wxGetApp().is_gl_version_greater_or_equal_to(3, 3)) {
//                buffer.render_primitive_type = TBuffer::ERenderPrimitiveType::InstancedModel;
//                buffer.shader = "gouraud_light_instanced";
//                buffer.model.model.init_from(diamond(16));
//                buffer.model.color = option_color(type);
//                buffer.model.instances.format = InstanceVBuffer::EFormat::InstancedModel;
//            }
//            else {
            if(type == EMoveType::Seam)
                buffer.visible = true;

                buffer.render_primitive_type = TBuffer::ERenderPrimitiveType::BatchedModel;
                buffer.vertices.format = VBuffer::EFormat::PositionNormal3;
                buffer.shader = "gouraud_light";

                buffer.model.data = diamond(16);
                buffer.model.color = option_color(type);
                buffer.model.instances.format = InstanceVBuffer::EFormat::BatchedModel;
//            }
            break;
        }
        case EMoveType::Wipe:
        case EMoveType::Extrude: {
            buffer.render_primitive_type = TBuffer::ERenderPrimitiveType::Triangle;
            buffer.vertices.format = VBuffer::EFormat::PositionNormal3;
            buffer.shader = "gouraud_light";
            break;
        }
        case EMoveType::Travel: {
            buffer.render_primitive_type = TBuffer::ERenderPrimitiveType::Line;
            buffer.vertices.format = VBuffer::EFormat::Position;
            buffer.shader = "flat";
            break;
        }
        }

        set_toolpath_move_type_visible(EMoveType::Extrude, true);
    }

    // initializes tool marker
    std::string filename;
    if (preset_bundle != nullptr) {
        const Preset* curr = &preset_bundle->printers.get_selected_preset();
        if (curr->is_system)
            filename = PresetUtils::system_printer_hotend_model(*curr);
        else {
            auto *printer_model = curr->config.opt<ConfigOptionString>("printer_model");
            if (printer_model != nullptr && ! printer_model->value.empty()) {
                filename = preset_bundle->get_hotend_model_for_printer_model(printer_model->value);
            }

            if (filename.empty()) {
                filename = preset_bundle->get_hotend_model_for_printer_model(PresetBundle::SM_DEFAULT_PRINTER_MODEL);
            }
        }
    }

    m_sequential_view.marker.init(filename);

    // initializes point sizes
    std::array<int, 2> point_sizes;
    ::glGetIntegerv(GL_ALIASED_POINT_SIZE_RANGE, point_sizes.data());
    m_detected_point_sizes = { static_cast<float>(point_sizes[0]), static_cast<float>(point_sizes[1]) };

    // BBS initialzed view_type items
    m_user_mode = mode;
    update_by_mode(m_user_mode);

    m_layers_slider->init_texture();

    m_gl_data_initialized = true;
    BOOST_LOG_TRIVIAL(info) << __FUNCTION__ << boost::format(": finished");
}

void GCodeViewer::on_change_color_mode(bool is_dark) {
    m_is_dark = is_dark;
    m_sequential_view.marker.on_change_color_mode(m_is_dark);
    m_sequential_view.gcode_window.on_change_color_mode(m_is_dark);
}

void GCodeViewer::set_scale(float scale)
{
    if(m_scale != scale)m_scale = scale;
    if (m_sequential_view.m_scale != scale) {
        m_sequential_view.m_scale = scale;
        m_sequential_view.marker.m_scale = scale;
        m_sequential_view.gcode_window.m_scale = scale; // ORCA
    }
}

void GCodeViewer::update_by_mode(ConfigOptionMode mode)
{
    view_type_items.clear();
    view_type_items_str.clear();
    options_items.clear();

    // BBS initialzed view_type items
    view_type_items.push_back(EViewType::FeatureType);
    view_type_items.push_back(EViewType::ColorPrint);
    view_type_items.push_back(EViewType::Feedrate);
    view_type_items.push_back(EViewType::Height);
    view_type_items.push_back(EViewType::Width);
    view_type_items.push_back(EViewType::VolumetricRate);
    view_type_items.push_back(EViewType::LayerTime);
view_type_items.push_back(EViewType::LayerTimeLog);
    view_type_items.push_back(EViewType::FanSpeed);
    view_type_items.push_back(EViewType::Temperature);
    //if (mode == ConfigOptionMode::comDevelop) {
    //    view_type_items.push_back(EViewType::Tool);
    //}
    // NEOTKO_REALCOLOR_TAG: hide (not disable) when the GPU/driver lacks FBO + float-texture
    // support — see realcolor_gpu_supported() above for why this is no longer a raw GL>=3.1
    // version check.
    if (realcolor_gpu_supported())
        view_type_items.push_back(EViewType::RealColor);

    // NEOTKO_GCODE_REPROCESSOR (s216): PRO-only entry in the same combo, mirroring the RealColor
    // gate above but keyed on neotko_libre_mode instead of GPU support — must be pushed here
    // (before the label loop below), not down with FilamentId, or it would render with no text in
    // the combo the way FilamentId deliberately does (that one is an internal-only render mode,
    // never meant to be user-selectable — see the temporary set_view_type(FilamentId) swap
    // elsewhere in this file).
    if (wxGetApp().app_config->get_bool("neotko_libre_mode"))
        view_type_items.push_back(EViewType::GCodeReprocessor);

    for (int i = 0; i < view_type_items.size(); i++) {
        view_type_items_str.push_back(get_view_type_string(view_type_items[i]));
    }

    // BBS for first layer inspection
    view_type_items.push_back(EViewType::FilamentId);

    options_items.push_back(EMoveType::Travel);
    options_items.push_back(EMoveType::Retract);
    options_items.push_back(EMoveType::Unretract);
    options_items.push_back(EMoveType::Wipe);
    //if (mode == ConfigOptionMode::comDevelop) {
    //    options_items.push_back(EMoveType::Tool_change);
    //}
    //BBS: seam is not real move and extrusion, put at last line
    options_items.push_back(EMoveType::Seam);
}

std::vector<int> GCodeViewer::get_plater_extruder()
{
    return m_plater_extruder;
}

// Extracts layer z-values, extruder ids, extrusion roles, and plater extruder
// ids from GCodeProcessorResult moves. Shared by the skip_toolpaths path in
// load() and by load_toolpaths(). Both call sites rely on this for layer
// slider, extruder legend, and role filtering.
void GCodeViewer::extract_layer_metadata(const GCodeProcessorResult& gcode_result)
{
    m_layers.reset();
    m_extruder_ids.clear();
    m_roles.clear();

    size_t last_travel_s_id = 0;
    size_t seams_count      = 0;
    for (size_t i = 0; i < m_moves_count; ++i) {
        const GCodeProcessorResult::MoveVertex& move = gcode_result.moves[i];
        if (move.type == EMoveType::Seam)
            ++seams_count;

        size_t move_id = i - seams_count;

        if (move.type == EMoveType::Extrude) {
            const double* last_z = m_layers.empty() ? nullptr : &m_layers.get_zs().back();
            const double  z      = static_cast<double>(move.position.z());
            if (last_z == nullptr || z < *last_z - EPSILON || *last_z + EPSILON < z)
                m_layers.append(z, { last_travel_s_id, move_id });
            else
                m_layers.get_endpoints().back().last = move_id;
            m_extruder_ids.emplace_back(move.extruder_id);
            if (i > 0)
                m_roles.emplace_back(move.extrusion_role);
        } else if (move.type == EMoveType::Travel) {
            // Upstream Snapmaker #765 (fdbd87498a): "> 0", no "> 1" (ver refresh_render_paths).
            if (move_id - last_travel_s_id > 0 && !m_layers.empty())
                m_layers.get_endpoints().back().last = move_id;
            last_travel_s_id = move_id;
        }
    }

    sort_remove_duplicates(m_roles);
    m_roles.shrink_to_fit();
    sort_remove_duplicates(m_extruder_ids);
    m_extruder_ids.shrink_to_fit();

    m_plater_extruder.clear();
    for (auto mid : m_extruder_ids) {
        int eid = static_cast<int>(mid);
        m_plater_extruder.push_back(++eid);
    }

    // replace layers for spiral vase mode
    if (!gcode_result.spiral_vase_layers.empty()) {
        m_layers.reset();
        for (const auto& layer : gcode_result.spiral_vase_layers)
            m_layers.append(layer.first, { layer.second.first, layer.second.second });
    }

    if (!m_layers.empty())
        m_layers_z_range = { 0, static_cast<unsigned int>(m_layers.size() - 1) };
}

//BBS: always load shell at preview
void GCodeViewer::load(const GCodeProcessorResult& gcode_result, const Print& print, const BuildVolume& build_volume,
                const std::vector<BoundingBoxf3>& exclude_bounding_box, ConfigOptionMode mode, bool only_gcode,
                bool skip_toolpaths)
{
    // avoid processing if called with the same gcode_result
    if (m_last_result_id == gcode_result.id) {
        //BBS: add logs
        BOOST_LOG_TRIVIAL(info) << __FUNCTION__ << boost::format(": the same id %1%, return directly, result %2% ") % m_last_result_id % (&gcode_result);
        return;
    }

   //BBS: add logs
  BOOST_LOG_TRIVIAL(info) << __FUNCTION__ << boost::format(": gcode result %1%, new id %2%, gcode file %3% ") % (&gcode_result) % m_last_result_id % gcode_result.filename;

    // Upstream Snapmaker #722 (f94b10af1f).
    // release gpu memory, if used.
    // OJO: esto TIENE que ir antes de armar m_loading. reset() se sale de vacio cuando m_loading
    // esta puesto, asi que armarlo primero se saltaria esta limpieza en silencio y los buffers del
    // gcode anterior se quedarian ahi para que load_toolpaths() les fuera anadiendo encima.
    reset();

    // load_toolpaths() de mas abajo bombea el bucle de eventos a traves de su dialogo de progreso
    // modal; un evento despachado puede reentrar en reset() (via reset_gcode_toolpaths) y poner
    // m_moves_count a 0 a mitad de vuelo, que es el underflow sin signo del reserve() de
    // load_toolpaths. Con la guardia armada, cualquier reset() reentrante se ignora. El ScopeGuard
    // la baja en todas las salidas, incluida una excepcion desde load_toolpaths().
    m_loading = true;
    ScopeGuard loading_guard([this]() { m_loading = false; });

    //BBS: add mutex for protection of gcode result
    gcode_result.lock();
    ScopeGuard unlock_guard([&gcode_result]() { gcode_result.unlock(); });
    //BBS: add safe check
    if (gcode_result.moves.size() == 0) {
        //result cleaned before slicing ,should return here
        BOOST_LOG_TRIVIAL(warning) << __FUNCTION__ << boost::format(": gcode result reset before, return directly!");
        return;
    }

    //BBS: move the id to the end of reset
    m_last_result_id = gcode_result.id;
    m_gcode_result = &gcode_result;
    m_only_gcode_in_preview = only_gcode;

    m_sequential_view.gcode_window.load_gcode(gcode_result.filename, gcode_result.lines_ends);

    //BBS: add only gcode mode
    //if (wxGetApp().is_gcode_viewer())
    if (m_only_gcode_in_preview)
        m_custom_gcode_per_print_z = gcode_result.custom_gcode_per_print_z;

    m_max_print_height = gcode_result.printable_height;

    // When skip_toolpaths is set (user confirmed memory warning), build layer metadata
    // via Z-scan but skip GPU vertex buffers entirely to avoid OOM.
    if (skip_toolpaths) {
        BOOST_LOG_TRIVIAL(warning) << __FUNCTION__ << boost::format(": skip_toolpaths=true, building layers only (no GPU vertex buffers), moves=%1%") % gcode_result.moves.size() << log_memory_info(true);
        m_moves_count = gcode_result.moves.size();
        m_extruders_count = gcode_result.extruders_count;

        // build sequential view gcode_ids and paths bounding box (skip-specific;
        // load_toolpaths builds these in separate passes during vertex extraction)
        for (size_t i = 0; i < m_moves_count; ++i) {
            const GCodeProcessorResult::MoveVertex& move = gcode_result.moves[i];
            if (move.type != EMoveType::Seam)
                m_sequential_view.gcode_ids.push_back(move.gcode_id);
            if (move.type == EMoveType::Extrude && move.extrusion_role != erCustom
                && move.width != 0.0f && move.height != 0.0f)
                m_paths_bounding_box.merge(move.position.cast<double>());
        }

        // shared layer/extruder/role metadata extraction (same as load_toolpaths)
        extract_layer_metadata(gcode_result);

        // set bounding box for camera framing
        if (m_paths_bounding_box.defined) {
            m_max_bounding_box = m_paths_bounding_box;
            m_max_bounding_box.merge(m_paths_bounding_box.max + m_sequential_view.marker.get_bounding_box().size().z() * Vec3d::UnitZ());
            // skip all_paths_inside() here: it iterates all moves again for
            // circular / convex beds, adding page faults. m_contained_in_bed
            // defaults to true (from reset), so no false warning is shown.
        }

        // initialize tool colors so render_legend() does not access an empty vector.
        // refresh() will be skipped by its guard, so colors must be set up here.
        if (!gcode_result.extruder_colors.empty())
            decode_colors(gcode_result.extruder_colors, m_tools.m_tool_colors);
        m_tools.m_tool_visibles.assign(m_tools.m_tool_colors.size(), true);
        for (size_t ci = 0; ci < m_tools.m_tool_colors.size(); ++ci)
            m_tools.m_tool_colors[ci] = adjust_color_for_rendering(m_tools.m_tool_colors[ci]);
        {
            ColorRGBA default_color;
            decode_color("#FF8000", default_color);
            while (m_tools.m_tool_colors.size() < std::max(size_t(1), gcode_result.extruders_count)) {
                m_tools.m_tool_colors.push_back(default_color);
                m_tools.m_tool_visibles.push_back(true);
            }
        }
        // no GPU vertex buffers were built, so there is nothing to render as toolpath
        m_no_render_path = true;
    } else {
        load_toolpaths(gcode_result, build_volume, exclude_bounding_box);
    }

    //BBS: add mutex for protection of gcode result
    if (m_layers.empty()) {
        return;   // Upstream Snapmaker #722: el unlock lo hace el ScopeGuard.
    }

    m_settings_ids = gcode_result.settings_ids;
    m_filament_diameters = gcode_result.filament_diameters;
    m_filament_densities = gcode_result.filament_densities;
    m_sequential_view.m_show_marker = false;

    //BBS: always load shell at preview
    /*if (wxGetApp().is_editor())
    {
        load_shells(print);
    }
    else {*/
    //BBS: add only gcode mode
    if (m_only_gcode_in_preview) {
        Pointfs printable_area;
        //BBS: add bed exclude area
        Pointfs bed_exclude_area = Pointfs();
        std::string texture;
        std::string model;

        if (!gcode_result.printable_area.empty()) {
            // bed shape detected in the gcode
            printable_area = gcode_result.printable_area;
            const auto bundle = wxGetApp().preset_bundle;
            if (bundle != nullptr && !m_settings_ids.printer.empty()) {
                const Preset* preset = bundle->printers.find_preset(m_settings_ids.printer);
                if (preset != nullptr) {
                    model = PresetUtils::system_printer_bed_model(*preset);
                    texture = PresetUtils::system_printer_bed_texture(*preset);
                }
            }

            //BBS: add bed exclude area
            if (!gcode_result.bed_exclude_area.empty())
                bed_exclude_area = gcode_result.bed_exclude_area;

            wxGetApp().plater()->set_bed_shape(printable_area, bed_exclude_area, gcode_result.printable_height, texture, model, gcode_result.printable_area.empty());
        }
        /*else {
            // adjust printbed size in dependence of toolpaths bbox
            const double margin = 10.0;
            const Vec2d min(m_paths_bounding_box.min.x() - margin, m_paths_bounding_box.min.y() - margin);
            const Vec2d max(m_paths_bounding_box.max.x() + margin, m_paths_bounding_box.max.y() + margin);

            const Vec2d size = max - min;
            printable_area = {
                { min.x(), min.y() },
                { max.x(), min.y() },
                { max.x(), min.y() + 0.442265 * size.y()},
                { max.x() - 10.0, min.y() + 0.4711325 * size.y()},
                { max.x() + 10.0, min.y() + 0.5288675 * size.y()},
                { max.x(), min.y() + 0.557735 * size.y()},
                { max.x(), max.y() },
                { min.x() + 0.557735 * size.x(), max.y()},
                { min.x() + 0.5288675 * size.x(), max.y() - 10.0},
                { min.x() + 0.4711325 * size.x(), max.y() + 10.0},
                { min.x() + 0.442265 * size.x(), max.y()},
                { min.x(), max.y() } };
        }*/
    }

    m_print_statistics = gcode_result.print_statistics;

    if (m_time_estimate_mode != PrintEstimatedStatistics::ETimeMode::Normal) {
        const float time = m_print_statistics.modes[static_cast<size_t>(m_time_estimate_mode)].time;
        if (time == 0.0f ||
            short_time(get_time_dhms(time)) == short_time(get_time_dhms(m_print_statistics.modes[static_cast<size_t>(PrintEstimatedStatistics::ETimeMode::Normal)].time)))
            m_time_estimate_mode = PrintEstimatedStatistics::ETimeMode::Normal;
    }

    // set to color print by default if use multi extruders
    if (m_extruder_ids.size() > 1) {
        for (int i = 0; i < view_type_items.size(); i++) {
            if (view_type_items[i] == EViewType::ColorPrint) {
                m_view_type_sel = i;
                break;
            }
        }

        set_view_type(EViewType::ColorPrint);
    }

    bool only_gcode_3mf = false;
    PartPlate* current_plate = wxGetApp().plater()->get_partplate_list().get_curr_plate();
    bool current_has_print_instances = current_plate->has_printable_instances();
    if (current_plate->is_slice_result_valid() && wxGetApp().model().objects.empty() && !current_has_print_instances)
        only_gcode_3mf = true;
    m_layers_slider->set_menu_enable(!(only_gcode || only_gcode_3mf));
    m_layers_slider->set_as_dirty();
    m_moves_slider->set_as_dirty();

    //BBS
    m_conflict_result = gcode_result.conflict_result;
    if (m_conflict_result) { m_conflict_result.value().layer = m_layers.get_l_at(m_conflict_result.value()._height); }

    //BBS: add logs
    // Upstream Snapmaker #722: gcode_result.unlock() y m_loading = false salen aqui por los ScopeGuard.
    BOOST_LOG_TRIVIAL(info) << __FUNCTION__ << boost::format(": finished, m_buffers size %1%!")%m_buffers.size();
}

// NEOTKO 20-oct-2026: con un G-code abierto suelto (m_only_gcode) el perfil editado es el del ÚLTIMO
// proyecto, no el de ese G-code (Sebas: el Cube_PLA de 0,1 mm se pesaba con los 0,12 de la babosa). En
// ese caso refresh() deja aquí el alto de capa típico del propio G-code (mediana de los saltos de Z); 0 =
// usar el perfil, como siempre.
static double s_realcolor_gcode_layer_height = 0.0;

void GCodeViewer::refresh(const GCodeProcessorResult& gcode_result, const std::vector<std::string>& str_tool_colors)
{
#if ENABLE_GCODE_VIEWER_STATISTICS
    auto start_time = std::chrono::high_resolution_clock::now();
#endif // ENABLE_GCODE_VIEWER_STATISTICS

    //BBS: add mutex for protection of gcode result
    gcode_result.lock();
    ScopeGuard unlock_guard([&gcode_result]() { gcode_result.unlock(); });   // Upstream Snapmaker #722

    //BBS: add safe check
    if (gcode_result.moves.size() == 0) {
        //result cleaned before slicing ,should return here
        BOOST_LOG_TRIVIAL(warning) << __FUNCTION__ << boost::format(": gcode result reset before, return directly!");
        return;
    }

    //BBS: add mutex for protection of gcode result
    if (m_moves_count == 0) {
        BOOST_LOG_TRIVIAL(warning) << __FUNCTION__ << boost::format(": gcode result m_moves_count is 0, return directly!");
        return;
    }

    // If load() took the Z-scan path (skip_toolpaths), m_no_render_path is true.
    // Skip all GPU rendering work here to avoid OOM.
    if (m_no_render_path) {
        BOOST_LOG_TRIVIAL(warning) << __FUNCTION__ << ": m_no_render_path is set, skipping toolpath rendering (no GPU buffers were built)";
        gcode_result.unlock();
        return;
    }

    wxBusyCursor busy;

    if (m_view_type == EViewType::Tool && !gcode_result.extruder_colors.empty()) {
        // update tool colors from config stored in the gcode
        decode_colors(gcode_result.extruder_colors, m_tools.m_tool_colors);
        m_tools.m_tool_visibles.assign(m_tools.m_tool_colors.size(), true);
    }
    else {
        // update tool colors
        decode_colors(str_tool_colors, m_tools.m_tool_colors);
        m_tools.m_tool_visibles.assign(m_tools.m_tool_colors.size(), true);
    }

    for (int i = 0; i < m_tools.m_tool_colors.size(); i++) {
        m_tools.m_tool_colors[i] = adjust_color_for_rendering(m_tools.m_tool_colors[i]);
    }
    ColorRGBA default_color;
    decode_color("#FF8000", default_color);
	// ensure there are enough colors defined
    while (m_tools.m_tool_colors.size() < std::max(size_t(1), gcode_result.extruders_count)) {
        m_tools.m_tool_colors.push_back(default_color);
        m_tools.m_tool_visibles.push_back(true);
    }

    // NEOTKO_REALCOLOR_TAG: rebuild the TD/rgb LUT from raw (non gamma-adjusted) filament colors,
    // so M4's Beer-Lambert math matches Sandwich Editor/Painter's preview exactly.
    s_realcolor_gcode_layer_height = 0.0;
    if (wxGetApp().plater() != nullptr && wxGetApp().plater()->only_gcode_mode() && m_layers.get_zs().size() > 2) {
        const std::vector<double>& zs = m_layers.get_zs();
        std::vector<double> dz;
        dz.reserve(zs.size());
        for (size_t i = 1; i < zs.size(); ++i)
            if (zs[i] - zs[i - 1] > 0.005)
                dz.push_back(zs[i] - zs[i - 1]);
        if (!dz.empty()) {
            std::nth_element(dz.begin(), dz.begin() + dz.size() / 2, dz.end());
            s_realcolor_gcode_layer_height = dz[dz.size() / 2];
        }
    }
    refresh_realcolor_materials(str_tool_colors);
    // NEOTKO 20-oct-2026: str_tool_colors trae detrás los colores de los filamentos MEZCLADOS (Color
    // Mixing), que en el G-code no son herramientas (se imprimen alternando las físicas). Sin esto la
    // ventana Filament finish enseñaba Filament 5, 6, 7… que RealColor nunca usa.
    if (gcode_result.extruders_count > 0)
        m_realcolor_tool_count = std::clamp(std::min(m_realcolor_tool_count, (int)gcode_result.extruders_count), 1, REALCOLOR_MAX_TOOLS);

    // update ranges for coloring / legend
    m_extrusions.reset_ranges();
    for (size_t i = 0; i < m_moves_count; ++i) {
        // skip first vertex
        if (i == 0)
            continue;

        const GCodeProcessorResult::MoveVertex& curr = gcode_result.moves[i];

        switch (curr.type)
        {
        case EMoveType::Extrude:
        {
            m_extrusions.ranges.height.update_from(round_to_bin(curr.height));
            m_extrusions.ranges.width.update_from(round_to_bin(curr.width));
            m_extrusions.ranges.fan_speed.update_from(curr.fan_speed);
            m_extrusions.ranges.temperature.update_from(curr.temperature);
            if (curr.delta_extruder > 0.005 && curr.travel_dist > 0.01) {
                // Ignore very tiny extrusions from flow rate calculation, because
                // it could give very imprecise result due to rounding in gcode generation
                if (curr.extrusion_role != erCustom || is_visible(erCustom))
                    m_extrusions.ranges.volumetric_rate.update_from(round_to_bin(curr.volumetric_rate()));
            }

            if (curr.layer_duration > 0.f) {
                m_extrusions.ranges.layer_duration.update_from(curr.layer_duration);
m_extrusions.ranges.layer_duration_log.update_from(curr.layer_duration);
            }
            [[fallthrough]];
        }
        case EMoveType::Travel:
        {
            if (m_buffers[buffer_id(curr.type)].visible)
                m_extrusions.ranges.feedrate.update_from(curr.feedrate);

            break;
        }
        default: { break; }
        }
    }

#if ENABLE_GCODE_VIEWER_STATISTICS
    m_statistics.refresh_time = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::high_resolution_clock::now() - start_time).count();
#endif // ENABLE_GCODE_VIEWER_STATISTICS

    // Upstream Snapmaker #722: el unlock lo hace el ScopeGuard al salir. refresh_render_paths()
    // no vuelve a coger este mutex, asi que sostenerlo un poco mas no puede bloquear.

    // update buffers' render paths
    refresh_render_paths();
    log_memory_used("Refreshed G-code extrusion paths, ");
}

// NEOTKO_REALCOLOR_TAG: same TD read idiom as GLGizmoColorStitchPainter::gizmo_materials()
// (GLGizmoColorStitchPainter.cpp) and SandwichDialog — app_config keys neotko_td_1..4, scalar,
// clamped [0.01,10.0]. rgb comes from the raw filament hex (str_tool_colors), NOT the
// gamma/shell-adjusted m_tools.m_tool_colors, so M4's Beer-Lambert math matches the
// Sandwich Editor/Painter preview exactly.
//
// 🚨 21-oct-2026: REVERTIDO. El TD va en MM en todo el fork (como HueForge y RealView, y como dice
// el tooltip «Transmission distance, in mm»). Multiplicarlo por la altura de capa hacía el
// filamento 1/altura_de_capa veces más opaco que en RealView (TD 5 a 0,2 mm = 1 mm). Lo que
// sigue es la historia de s166, que fue en la dirección contraria:
//
// UNIT FIX (s166): neotko_td_N is defined everywhere ELSE in ratio-units — a fraction of
// ONE nominal layer height, per ColorSci.hpp's own doc comment and confirmed by every other
// consumer (SandwichDialog::blend_preview_zone, GLGizmoColorStitchPainter::gizmo_materials):
// they always divide a `ratio` that is itself layer-height-relative (SurfacePass::ratio,
// Slice::ratio) by this same td, never a physical mm length. RealColor is the one place that
// composites against a REAL mm thickness per peel (`u_thickness` = render_path's physical
// height, see render_toolpaths_realcolor()) — so feeding it the raw ratio-units td silently
// mixed units: `T = 0.1^(thickness_mm / td_ratio)` treats a td of e.g. 2.18 as "2.18mm",
// when it actually means "2.18 nominal layers", i.e. ~2.18*layer_height mm. That made every
// material ~1/layer_height times MORE transmissive than the gizmo/painter previews (at a
// typical 0.2mm layer height, ~5x too translucent), so multi-pass tops never converged to
// solid within any sane peel budget and rendered washed/gray. Bake the same nominal layer
// height the gizmo uses (GLGizmoColorStitchPainter_layer_height's exact idiom) into td here,
// once, at the source — every downstream consumer (accum shader's u_material_td[], and the
// n_max peel-budget heuristic in render_toolpaths_realcolor which already compares td against
// a mm-space min_layer_h) then works in consistent mm-space without further changes.
// NEOTKO_REALCOLOR_TAG s251b (idea A de docs/FUTURE/REALCOLOR_ANISOTROPIC_SHEEN_PLAN.md §5-bis):
// ACABADO POR FILAMENTO. Tabla de presets → (gloss_mul, rough_offset, aniso_mul).
//
// 🔑 NO ES UNA ESCALA NUEVA: es la tabla de PHOTO_MODE_PLAN.md §8 (F3), que ya está shippeada en el
// renderer de shells, traducida al par de RealColor. La traducción es mecánica y se deja escrita
// para que nadie la "mejore" a ojo más adelante:
//
//   rough_offset = roughness_photomode − 0.45   (0.45 = el Plastic de aquella tabla, o sea el neutro)
//   gloss_mul    = spec_level_photomode / 0.5   (0.5  = idem)
//
//   | Preset      | PhotoMode (rough, metallic, spec) | Aquí (gloss_mul, rough_offset, aniso_mul) |
//   | Plastic     | 0.45  0.00  0.50                  | 1.00   0.00   1.00                        |
//   | Glossy      | 0.12  0.00  0.60                  | 1.20  −0.33   1.30                        |
//   | Matte PLA   | 0.80  0.00  0.25                  | 0.50  +0.35   0.25                        |
//   | Rubber TPU  | 0.90  0.00  0.15                  | 0.30  +0.45   0.10                        |
//   | Metal       | 0.25  1.00   —                    | 1.30  −0.20   2.00                        |
//   | Silk        | 0.30  0.45  0.50                  | 1.00  −0.15   1.80                        |
//
// ⚠️ DOS COLUMNAS NO SALEN DE LA TRADUCCIÓN Y HAY QUE SABERLO:
//
// 1. **El aniso_mul es criterio, no conversión.** RealColor no tiene canal `metallic`; lo que en
//    Photo Mode hacía que un silk pareciera medio metálico, aquí lo hace precisamente el brillo
//    anisótropo — que es dispersión CON ESTRUCTURA, o sea el mecanismo físico real detrás del
//    aspecto "silk". Por eso metallic se mapea sobre esta columna (silk 0.45 → 1.80, metal 1.0 →
//    2.00) y los mates caen por debajo de 1. El ORDEN relativo lo defiendo; los absolutos son para
//    calibrar contra una foto, igual que el resto de la tabla por role.
// 2. **Metal no tiene spec_level en el original** (su especular va tintado con el color base, cosa
//    que aquí no existe). El 1.30 está puesto a mano y a propósito, no traducido.
static std::array<float, 3> realcolor_finish_preset_values(int preset)
{
    switch (static_cast<GCodeViewer::RealColorFinishPreset>(preset)) {
    case GCodeViewer::RealColorFinishPreset::Glossy: return { 1.20f, -0.33f, 1.30f };
    case GCodeViewer::RealColorFinishPreset::Matte:  return { 0.50f,  0.35f, 0.25f };
    case GCodeViewer::RealColorFinishPreset::Rubber: return { 0.30f,  0.45f, 0.10f };
    case GCodeViewer::RealColorFinishPreset::Metal:  return { 1.30f, -0.20f, 2.00f };
    case GCodeViewer::RealColorFinishPreset::Silk:   return { 1.00f, -0.15f, 1.80f };
    case GCodeViewer::RealColorFinishPreset::Plastic:
    default:                                         return { 1.00f,  0.00f, 1.00f };
    }
}

// NEOTKO_REALCOLOR_TAG s251b: nombres para el combo. Mismo orden que el enum y que la tabla de
// Photo Mode — el orden relativo (de más mate a más brillante) es información, no decoración.
static const char* realcolor_finish_preset_name(int preset)
{
    switch (static_cast<GCodeViewer::RealColorFinishPreset>(preset)) {
    case GCodeViewer::RealColorFinishPreset::Glossy: return "Glossy / resin";
    case GCodeViewer::RealColorFinishPreset::Matte:  return "Matte PLA";
    case GCodeViewer::RealColorFinishPreset::Rubber: return "Rubber / TPU";
    case GCodeViewer::RealColorFinishPreset::Metal:  return "Metal";
    case GCodeViewer::RealColorFinishPreset::Silk:   return "Silk";
    case GCodeViewer::RealColorFinishPreset::Custom: return "Custom";
    case GCodeViewer::RealColorFinishPreset::Plastic:
    default:                                         return "Plastic";
    }
}

// NEOTKO_REALCOLOR_TAG s251b: ¿los tres valores coinciden con algún preset de la tabla? Devuelve el
// preset, o Custom si el usuario los ha movido a mano. Se recalcula en vez de guardarse como fuente
// de verdad: así un .conf editado a mano, o un preset que cambie de valores en una versión futura,
// no dejan la etiqueta mintiendo sobre lo que realmente se está dibujando.
static int realcolor_finish_match_preset(const std::array<float, 3>& v)
{
    for (int p = 0; p <= (int)GCodeViewer::RealColorFinishPreset::Silk; ++p) {
        const std::array<float, 3> pv = realcolor_finish_preset_values(p);
        if (std::abs(pv[0] - v[0]) < 1e-3f && std::abs(pv[1] - v[1]) < 1e-3f && std::abs(pv[2] - v[2]) < 1e-3f)
            return p;
    }
    return (int)GCodeViewer::RealColorFinishPreset::Custom;
}

// NEOTKO_REALCOLOR_TAG s251e: la altura de capa nominal con la que se hornea el TD a mm. Extraído a
// helper porque ahora lo necesitan DOS sitios: refresh_realcolor_materials() y la ventana de
// materiales, que edita el TD en vivo. Tienen que usar exactamente el mismo número o el preview
// mostraría un TD distinto del que se acaba de guardar.
static double realcolor_nominal_layer_height()
{
    if (s_realcolor_gcode_layer_height > 0.001)
        return s_realcolor_gcode_layer_height;
    double h = 0.2;
    if (wxGetApp().preset_bundle != nullptr) {
        if (auto* o = wxGetApp().preset_bundle->prints.get_edited_preset()
                          .config.option<ConfigOptionFloat>("layer_height"))
            if (o->value > 0.001) h = o->value;
    }
    return h;
}

void GCodeViewer::refresh_realcolor_materials(const std::vector<std::string>& str_tool_colors)
{
    std::vector<std::string> hex = str_tool_colors;
    // NEOTKO_REALCOLOR_TAG s253: se rellena hasta REALCOLOR_MAX_TOOLS, no hasta 4. Los slots sin
    // filamento real quedan en gris neutro y TD 1.0: nunca se dibujan (ningún path los referencia),
    // pero el shader indexa la tabla con u_tool_id sin comprobar nada, así que TIENE que estar
    // entera. Es justo el agujero que producía los negros del bug de s253.
    // Cuántos hay de verdad, antes de rellenar: es lo que la ventana de materiales enseñará.
    m_realcolor_tool_count = std::clamp((int)hex.size(), 1, REALCOLOR_MAX_TOOLS);
    while ((int)hex.size() < REALCOLOR_MAX_TOOLS) hex.push_back("#808080");

    auto* ac = wxGetApp().app_config;
    for (int t = 0; t < REALCOLOR_MAX_TOOLS; ++t) {
        if (!decode_color(hex[t], m_realcolor_materials.rgb[t]))
            m_realcolor_materials.rgb[t] = ColorRGB(0.5f, 0.5f, 0.5f);

        float td = 1.f;
        if (ac) {
            const std::string v = ac->get("neotko_td_" + std::to_string(t + 1));
            try { if (!v.empty()) td = std::stof(v); } catch (...) {}
        }
        td = std::max(0.01f, std::min(10.f, td));

        // NEOTKO_REALCOLOR_TAG s251e: 🚨 UNA EDICIÓN DE TD SIN GUARDAR MANDA SOBRE app_config.
        // Este refresh se dispara por cosas ajenas a la ventana (un reslice, un cambio de colores),
        // y sin este guard le devolvería al usuario los valores del disco en mitad de una
        // calibración a ojo — perdiendo el trabajo sin decir nada y, peor, dejando el slider
        // marcando un número que ya no es el que se está dibujando.
        if (m_realcolor_td_dirty)
            td = std::max(0.01f, std::min(10.f, m_realcolor_td_edit[t]));
        else
            m_realcolor_td_edit[t] = td; // espejo limpio, listo para cuando se abra la ventana

        // 21-oct-2026: el TD va en mm, como HueForge y RealView (ver el aviso de arriba).
        m_realcolor_materials.td[t] = td;

        // NEOTKO_REALCOLOR_TAG s251b: acabado óptico del slot. Mismo sitio y misma forma que el TD
        // de arriba (app_config, por slot, clave numerada) porque es la misma clase de dato: una
        // propiedad del MATERIAL que la vista necesita y que no pertenece a ningún preset de
        // impresión. Ausente = Plastic, que es el neutro exacto — o sea que una instalación que
        // nunca abra la ventana se ve igual que antes de s251b.
        std::array<float, 3> fin = realcolor_finish_preset_values((int)RealColorFinishPreset::Plastic);
        if (ac) {
            const std::string v = ac->get("neotko_finish_" + std::to_string(t + 1));
            if (!v.empty()) {
                // Formato "gloss,rough,aniso". Si está corrupto o a medias se cae al neutro entero
                // en vez de a un híbrido a medio parsear.
                std::array<float, 3> parsed{};
                std::stringstream ss(v);
                std::string tok;
                int n = 0;
                bool ok = true;
                while (n < 3 && std::getline(ss, tok, ',')) {
                    try { parsed[n] = std::stof(tok); } catch (...) { ok = false; break; }
                    ++n;
                }
                if (ok && n == 3)
                    fin = parsed;
            }
        }
        // Acotados aquí y no sólo en la UI: app_config es un fichero de texto que el usuario puede
        // editar, y un gloss negativo o un aniso enorme se comerían la imagen sin decir por qué.
        fin[0] = std::max(0.0f, std::min(3.0f, fin[0]));
        fin[1] = std::max(-1.0f, std::min(1.0f, fin[1]));
        fin[2] = std::max(0.0f, std::min(3.0f, fin[2]));
        m_realcolor_materials.finish[t] = fin;
        m_realcolor_materials.finish_preset[t] = realcolor_finish_match_preset(fin);
    }
    m_realcolor_materials.valid = true;
}

void GCodeViewer::refresh_render_paths()
{
    refresh_render_paths(false, false);
}

void GCodeViewer::update_shells_color_by_extruder(const DynamicPrintConfig *config)
{
    if (config != nullptr)
        m_shells.volumes.update_colors_by_extruder(config, false);
}

void GCodeViewer::set_shell_transparency(float alpha) { m_shells.volumes.set_transparency(alpha); }

//BBS: always load shell at preview
void GCodeViewer::reset_shell()
{
    m_shells.volumes.clear();
    m_shells.print_id = -1;
    m_shell_bounding_box = BoundingBoxf3();
}

void GCodeViewer::reset()
{
    // Upstream Snapmaker #722 (f94b10af1f): reentrada desde el bucle de eventos que bombea el
    // dialogo de progreso de load_toolpaths(). Ver load().
    if (m_loading)
        return;
    //BBS: should also reset the result id
    BOOST_LOG_TRIVIAL(info) << __FUNCTION__ << boost::format(": current result id %1% ")%m_last_result_id;
    m_last_result_id = -1;
    //BBS: add only gcode mode
    m_only_gcode_in_preview = false;

    m_moves_count = 0;
    m_ssid_to_moveid_map.clear();
    m_ssid_to_moveid_map.shrink_to_fit();
    for (TBuffer& buffer : m_buffers) {
        buffer.reset();
    }
    m_paths_bounding_box = BoundingBoxf3();
    m_max_bounding_box = BoundingBoxf3();
    m_max_print_height = 0.0f;
    m_tools.m_tool_colors = std::vector<ColorRGBA>();
    m_tools.m_tool_visibles = std::vector<bool>();
    m_extruders_count = 0;
    m_extruder_ids = std::vector<unsigned char>();
    m_filament_diameters = std::vector<float>();
    m_filament_densities = std::vector<float>();
    m_extrusions.reset_ranges();
    //BBS: always load shell at preview
    //m_shells.volumes.clear();
    m_layers.reset();
    m_layers_z_range = { 0, 0 };
    m_roles = std::vector<ExtrusionRole>();
    m_print_statistics.reset();
    m_custom_gcode_per_print_z = std::vector<CustomGCode::Item>();
    m_sequential_view.gcode_window.reset();
#if ENABLE_GCODE_VIEWER_STATISTICS
    m_statistics.reset_all();
#endif // ENABLE_GCODE_VIEWER_STATISTICS
    m_contained_in_bed = true;

    // NEOTKO_GCODE_REPROCESSOR (s216e): reset() runs once per genuinely NEW gcode_result — the
    // start of load(), guarded there by the m_last_result_id check, so this doesn't fire on
    // trivial re-renders. m_expert_reprocessor.loaded_from_config previously stuck at true for
    // the lifetime of this GCodeViewer instance once ANY project's rules had been read, so
    // opening a second (or the same) project later in the same running session never re-read
    // "expert_gcode_reprocessor_rules" from that project's own project_config — the panel just
    // kept showing whatever the FIRST project in the session had loaded (or nothing, if that one
    // had none). Confirmed via a real repro: a project with a valid, non-empty
    // expert_gcode_reprocessor_rules JSON (checked directly inside its saved .3mf) showed an
    // empty chart in both GLOBAL and BY TOOL after switching to it from another project without
    // restarting the whole app. Resetting the whole struct here forces
    // render_expert_gcode_reprocessor_panel() to re-read project_config fresh the next time it
    // renders, same as a first load.
    m_expert_reprocessor = ExpertReprocessorPanelState();
    m_no_render_path = false;
}

//BBS: GUI refactor: add canvas width and height
void GCodeViewer::render(int canvas_width, int canvas_height, int right_margin)
{
#if ENABLE_GCODE_VIEWER_STATISTICS
    m_statistics.reset_opengl();
    m_statistics.total_instances_gpu_size = 0;
#endif // ENABLE_GCODE_VIEWER_STATISTICS

    glsafe(::glEnable(GL_DEPTH_TEST));
    render_shells(canvas_width, canvas_height);

    if (m_roles.empty())
        return;

    // NEOTKO_REALCOLOR_TAG: RealColor has its own pipeline (depth peel + Beer-Lambert
    // accumulate, idle-cached) — everything else keeps the existing flat-color path untouched.
    if (m_view_type == EViewType::RealColor)
        render_toolpaths_realcolor(canvas_width, canvas_height);
    else
        render_toolpaths();
    float legend_height = 0.0f;
    // NEOTKO_GCODE_REPROCESSOR (s216): render_expert_gcode_reprocessor_panel() now renders inside
    // the Legend window itself (early-return branch right after the m_fold check, when
    // m_view_type == EViewType::GCodeReprocessor) — no separate call needed here anymore.
    render_legend(legend_height, canvas_width, canvas_height, right_margin);

    if (m_user_mode != wxGetApp().get_mode()) {
        update_by_mode(wxGetApp().get_mode());
        m_user_mode = wxGetApp().get_mode();
    }

    //BBS fixed bottom_margin for space to render horiz slider
    int bottom_margin = SLIDER_BOTTOM_MARGIN * GCODE_VIEWER_SLIDER_SCALE;
    // NEOTKO: el marcador tambien debe salir cuando lo acotado es el INICIO (last puede seguir al final).
    m_sequential_view.m_show_marker = m_sequential_view.m_show_marker ||
        ((m_sequential_view.current.last != m_sequential_view.endpoints.last ||
          m_sequential_view.current.first != m_sequential_view.endpoints.first) && !m_no_render_path);
    // BBS fixed buttom margin. m_moves_slider.pos_y
    m_sequential_view.render(!m_no_render_path, legend_height, canvas_width, canvas_height - bottom_margin * m_scale, right_margin * m_scale, m_view_type);
#if ENABLE_GCODE_VIEWER_STATISTICS
    render_statistics();
#endif // ENABLE_GCODE_VIEWER_STATISTICS

    //BBS render slider
    render_slider(canvas_width, canvas_height);
}

#define ENABLE_CALIBRATION_THUMBNAIL_OUTPUT 0
#if ENABLE_CALIBRATION_THUMBNAIL_OUTPUT
static void debug_calibration_output_thumbnail(const ThumbnailData& thumbnail_data)
{
    // debug export of generated image
    wxImage image(thumbnail_data.width, thumbnail_data.height);
    image.InitAlpha();

    for (unsigned int r = 0; r < thumbnail_data.height; ++r)
    {
        unsigned int rr = (thumbnail_data.height - 1 - r) * thumbnail_data.width;
        for (unsigned int c = 0; c < thumbnail_data.width; ++c)
        {
            unsigned char* px = (unsigned char*)thumbnail_data.pixels.data() + 4 * (rr + c);
            image.SetRGB((int)c, (int)r, px[0], px[1], px[2]);
            image.SetAlpha((int)c, (int)r, px[3]);
        }
    }

    image.SaveFile("D:/calibrate.png", wxBITMAP_TYPE_PNG);
}
#endif

void GCodeViewer::_render_calibration_thumbnail_internal(ThumbnailData& thumbnail_data, const ThumbnailsParams& thumbnail_params, PartPlateList& partplate_list, OpenGLManager& opengl_manager)
{
    int plate_idx = thumbnail_params.plate_id;
    PartPlate* plate = partplate_list.get_plate(plate_idx);
    BoundingBoxf3 plate_box = plate->get_bounding_box(false);
    plate_box.min.z() = 0.0;
    plate_box.max.z() = 0.0;
    Vec3d center = plate_box.center();

#if 1
    Camera camera;
    camera.set_viewport(0, 0, thumbnail_data.width, thumbnail_data.height);
    camera.apply_viewport();
    camera.set_scene_box(plate_box);
    camera.set_type(Camera::EType::Ortho);
    camera.set_target(center);
    camera.select_view("top");
    camera.zoom_to_box(plate_box, 1.0f);
    camera.apply_projection(plate_box);

    auto render_as_triangles = [
#if ENABLE_GCODE_VIEWER_STATISTICS
        this
#endif // ENABLE_GCODE_VIEWER_STATISTICS
    ](TBuffer &buffer, std::vector<RenderPath>::iterator it_path, std::vector<RenderPath>::iterator it_end, GLShaderProgram& shader, int uniform_color) {
        for (auto it = it_path; it != it_end && it_path->ibuffer_id == it->ibuffer_id; ++it) {
            const RenderPath& path = *it;
            // Some OpenGL drivers crash on empty glMultiDrawElements, see GH #7415.
            assert(!path.sizes.empty());
            assert(!path.offsets.empty());
            shader.set_uniform(uniform_color, path.color);
            glsafe(::glMultiDrawElements(GL_TRIANGLES, (const GLsizei*)path.sizes.data(), GL_UNSIGNED_SHORT, (const void* const*)path.offsets.data(), (GLsizei)path.sizes.size()));
#if ENABLE_GCODE_VIEWER_STATISTICS
            ++m_statistics.gl_multi_triangles_calls_count;
#endif // ENABLE_GCODE_VIEWER_STATISTICS
        }
    };

    auto render_as_instanced_model = [
#if ENABLE_GCODE_VIEWER_STATISTICS
        this
#endif // ENABLE_GCODE_VIEWER_STATISTICS
    ](TBuffer& buffer, GLShaderProgram& shader) {
        for (auto& range : buffer.model.instances.render_ranges.ranges) {
            if (range.vbo == 0 && range.count > 0) {
                glsafe(::glGenBuffers(1, &range.vbo));
                glsafe(::glBindBuffer(GL_ARRAY_BUFFER, range.vbo));
                glsafe(::glBufferData(GL_ARRAY_BUFFER, range.count * buffer.model.instances.instance_size_bytes(), (const void*)&buffer.model.instances.buffer[range.offset * buffer.model.instances.instance_size_floats()], GL_STATIC_DRAW));
                glsafe(::glBindBuffer(GL_ARRAY_BUFFER, 0));
            }

            if (range.vbo > 0) {
                buffer.model.model.set_color(range.color);
                buffer.model.model.render_instanced(range.vbo, range.count);
#if ENABLE_GCODE_VIEWER_STATISTICS
                ++m_statistics.gl_instanced_models_calls_count;
                m_statistics.total_instances_gpu_size += static_cast<int64_t>(range.count * buffer.model.instances.instance_size_bytes());
#endif // ENABLE_GCODE_VIEWER_STATISTICS
            }
        }
    };

#if ENABLE_GCODE_VIEWER_STATISTICS
    auto render_as_batched_model = [this](TBuffer& buffer, GLShaderProgram& shader) {
#else
    auto render_as_batched_model = [](TBuffer& buffer, GLShaderProgram& shader, int position_id, int normal_id) {
#endif // ENABLE_GCODE_VIEWER_STATISTICS

        struct Range
        {
            unsigned int first;
            unsigned int last;
            bool intersects(const Range& other) const { return (other.last < first || other.first > last) ? false : true; }
        };
        Range buffer_range = { 0, 0 };
        size_t indices_per_instance = buffer.model.data.indices_count();

        for (size_t j = 0; j < buffer.indices.size(); ++j) {
            const IBuffer& i_buffer = buffer.indices[j];
            buffer_range.last = buffer_range.first + i_buffer.count / indices_per_instance;
            glsafe(::glBindBuffer(GL_ARRAY_BUFFER, i_buffer.vbo));
            if (position_id != -1) {
                glsafe(::glVertexAttribPointer(position_id, buffer.vertices.position_size_floats(), GL_FLOAT, GL_FALSE, buffer.vertices.vertex_size_bytes(), (const void*)buffer.vertices.position_offset_bytes()));
                glsafe(::glEnableVertexAttribArray(position_id));
            }
            bool has_normals = buffer.vertices.normal_size_floats() > 0;
            if (has_normals) {
                if (normal_id != -1) {
                    glsafe(::glVertexAttribPointer(normal_id, buffer.vertices.normal_size_floats(), GL_FLOAT, GL_FALSE, buffer.vertices.vertex_size_bytes(), (const void*)buffer.vertices.normal_offset_bytes()));
                    glsafe(::glEnableVertexAttribArray(normal_id));
                }
            }

            glsafe(::glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, i_buffer.ibo));

            for (auto& range : buffer.model.instances.render_ranges.ranges) {
                Range range_range = { range.offset, range.offset + range.count };
                if (range_range.intersects(buffer_range)) {
                    shader.set_uniform("uniform_color", range.color);
                    unsigned int offset = (range_range.first > buffer_range.first) ? range_range.first - buffer_range.first : 0;
                    size_t offset_bytes = static_cast<size_t>(offset) * indices_per_instance * sizeof(IBufferType);
                    Range render_range = { std::max(range_range.first, buffer_range.first), std::min(range_range.last, buffer_range.last) };
                    size_t count = static_cast<size_t>(render_range.last - render_range.first) * indices_per_instance;
                    if (count > 0) {
                        glsafe(::glDrawElements(GL_TRIANGLES, (GLsizei)count, GL_UNSIGNED_SHORT, (const void*)offset_bytes));
#if ENABLE_GCODE_VIEWER_STATISTICS
                        ++m_statistics.gl_batched_models_calls_count;
#endif // ENABLE_GCODE_VIEWER_STATISTICS
                    }
                }
            }

            glsafe(::glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0));
            
            if (normal_id != -1)
                glsafe(::glDisableVertexAttribArray(normal_id));
            if (position_id != -1)
                glsafe(::glDisableVertexAttribArray(position_id));
            glsafe(::glBindBuffer(GL_ARRAY_BUFFER, 0));

            buffer_range.first = buffer_range.last;
        }
    };

    unsigned char begin_id = buffer_id(EMoveType::Retract);
    unsigned char end_id = buffer_id(EMoveType::Count);

    BOOST_LOG_TRIVIAL(info) << boost::format("render_calibration_thumbnail: begin_id %1%, end_id %2%")%begin_id %end_id;
    for (unsigned char i = begin_id; i < end_id; ++i) {
        TBuffer& buffer = m_buffers[i];
        if (!buffer.visible || !buffer.has_data())
            continue;

        GLShaderProgram* shader = opengl_manager.get_shader("flat");
        if (shader != nullptr) {
            shader->start_using();

            shader->set_uniform("view_model_matrix", camera.get_view_matrix());
            shader->set_uniform("projection_matrix", camera.get_projection_matrix());
            int position_id = shader->get_attrib_location("v_position");
            int normal_id   = shader->get_attrib_location("v_normal");

            if (buffer.render_primitive_type == TBuffer::ERenderPrimitiveType::InstancedModel) {
                //shader->set_uniform("emission_factor", 0.25f);
                render_as_instanced_model(buffer, *shader);
                //shader->set_uniform("emission_factor", 0.0f);
            }
            else if (buffer.render_primitive_type == TBuffer::ERenderPrimitiveType::BatchedModel) {
                //shader->set_uniform("emission_factor", 0.25f);
                render_as_batched_model(buffer, *shader, position_id, normal_id);
                //shader->set_uniform("emission_factor", 0.0f);
            }
            else {
                int uniform_color = shader->get_uniform_location("uniform_color");
                auto it_path = buffer.render_paths.begin();
                for (unsigned int ibuffer_id = 0; ibuffer_id < static_cast<unsigned int>(buffer.indices.size()); ++ibuffer_id) {
                    const IBuffer& i_buffer = buffer.indices[ibuffer_id];
                    // Skip all paths with ibuffer_id < ibuffer_id.
                    for (; it_path != buffer.render_paths.end() && it_path->ibuffer_id < ibuffer_id; ++it_path);
                    if (it_path == buffer.render_paths.end() || it_path->ibuffer_id > ibuffer_id)
                        // Not found. This shall not happen.
                        continue;

                    glsafe(::glBindBuffer(GL_ARRAY_BUFFER, i_buffer.vbo));
                    if (position_id != -1) {
                        glsafe(::glVertexAttribPointer(position_id, buffer.vertices.position_size_floats(), GL_FLOAT, GL_FALSE, buffer.vertices.vertex_size_bytes(), (const void*)buffer.vertices.position_offset_bytes()));
                        glsafe(::glEnableVertexAttribArray(position_id));
                    }
                    bool has_normals = false;// buffer.vertices.normal_size_floats() > 0;
                    if (has_normals) {
                        if (normal_id != -1) {
                            glsafe(::glVertexAttribPointer(normal_id, buffer.vertices.normal_size_floats(), GL_FLOAT, GL_FALSE, buffer.vertices.vertex_size_bytes(), (const void*)buffer.vertices.normal_offset_bytes()));
                            glsafe(::glEnableVertexAttribArray(normal_id));
                        }
                    }

                    glsafe(::glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, i_buffer.ibo));

                    // Render all elements with it_path->ibuffer_id == ibuffer_id, possible with varying colors.
                    switch (buffer.render_primitive_type)
                    {
                    case TBuffer::ERenderPrimitiveType::Triangle: {
                        render_as_triangles(buffer, it_path, buffer.render_paths.end(), *shader, uniform_color);
                        break;
                    }
                    default: { break; }
                    }

                    glsafe(::glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0));
                    
                    if (normal_id != -1)
                        glsafe(::glDisableVertexAttribArray(normal_id));
                    if (position_id != -1)
                        glsafe(::glDisableVertexAttribArray(position_id));

                    glsafe(::glBindBuffer(GL_ARRAY_BUFFER, 0));
                }
            }

            shader->stop_using();
        }
        else {
            BOOST_LOG_TRIVIAL(info) << boost::format("render_calibration_thumbnail: can not find shader");
        }
    }
#endif
    BOOST_LOG_TRIVIAL(info) << boost::format("render_calibration_thumbnail: exit");

}

void GCodeViewer::_render_calibration_thumbnail_framebuffer(ThumbnailData& thumbnail_data, unsigned int w, unsigned int h, const ThumbnailsParams& thumbnail_params, PartPlateList& partplate_list, OpenGLManager& opengl_manager)
{
    BOOST_LOG_TRIVIAL(info) << boost::format("render_calibration_thumbnail prepare: width %1%, height %2%")%w %h;
    thumbnail_data.set(w, h);
    if (!thumbnail_data.is_valid())
        return;

    //TODO bool multisample = m_multisample_allowed;
    bool multisample = OpenGLManager::can_multisample();
    //if (!multisample)
    //    glsafe(::glEnable(GL_MULTISAMPLE));

    GLint max_samples;
    glsafe(::glGetIntegerv(GL_MAX_SAMPLES, &max_samples));
    GLsizei num_samples = max_samples / 2;

    GLuint render_fbo;
    glsafe(::glGenFramebuffers(1, &render_fbo));
    glsafe(::glBindFramebuffer(GL_FRAMEBUFFER, render_fbo));
    BOOST_LOG_TRIVIAL(info) << boost::format("render_calibration_thumbnail prepare: max_samples %1%, multisample %2%, render_fbo %3%")%max_samples %multisample %render_fbo;

    GLuint render_tex = 0;
    GLuint render_tex_buffer = 0;
    if (multisample) {
        // use renderbuffer instead of texture to avoid the need to use glTexImage2DMultisample which is available only since OpenGL 3.2
        glsafe(::glGenRenderbuffers(1, &render_tex_buffer));
        glsafe(::glBindRenderbuffer(GL_RENDERBUFFER, render_tex_buffer));
        glsafe(::glRenderbufferStorageMultisample(GL_RENDERBUFFER, num_samples, GL_RGBA8, w, h));
        glsafe(::glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, render_tex_buffer));
    }
    else {
        glsafe(::glGenTextures(1, &render_tex));
        glsafe(::glBindTexture(GL_TEXTURE_2D, render_tex));
        glsafe(::glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr));
        glsafe(::glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR));
        glsafe(::glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR));
        glsafe(::glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, render_tex, 0));
    }

    GLuint render_depth;
    glsafe(::glGenRenderbuffers(1, &render_depth));
    glsafe(::glBindRenderbuffer(GL_RENDERBUFFER, render_depth));
    if (multisample)
        glsafe(::glRenderbufferStorageMultisample(GL_RENDERBUFFER, num_samples, GL_DEPTH_COMPONENT24, w, h));
    else
        glsafe(::glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT, w, h));

    glsafe(::glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, render_depth));

    GLenum drawBufs[] = { GL_COLOR_ATTACHMENT0 };
    glsafe(::glDrawBuffers(1, drawBufs));


    if (::glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE) {
        _render_calibration_thumbnail_internal(thumbnail_data, thumbnail_params, partplate_list, opengl_manager);

        if (multisample) {
            GLuint resolve_fbo;
            glsafe(::glGenFramebuffers(1, &resolve_fbo));
            glsafe(::glBindFramebuffer(GL_FRAMEBUFFER, resolve_fbo));

            GLuint resolve_tex;
            glsafe(::glGenTextures(1, &resolve_tex));
            glsafe(::glBindTexture(GL_TEXTURE_2D, resolve_tex));
            glsafe(::glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr));
            glsafe(::glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR));
            glsafe(::glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR));
            glsafe(::glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, resolve_tex, 0));

            glsafe(::glDrawBuffers(1, drawBufs));

            if (::glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE) {
                glsafe(::glBindFramebuffer(GL_READ_FRAMEBUFFER, render_fbo));
                glsafe(::glBindFramebuffer(GL_DRAW_FRAMEBUFFER, resolve_fbo));
                glsafe(::glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_LINEAR));

                glsafe(::glBindFramebuffer(GL_READ_FRAMEBUFFER, resolve_fbo));
                glsafe(::glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, (void*)thumbnail_data.pixels.data()));
            }

            glsafe(::glDeleteTextures(1, &resolve_tex));
            glsafe(::glDeleteFramebuffers(1, &resolve_fbo));
        }
        else
            glsafe(::glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, (void*)thumbnail_data.pixels.data()));
    }
#if ENABLE_CALIBRATION_THUMBNAIL_OUTPUT
     debug_calibration_output_thumbnail(thumbnail_data);
#endif

     glsafe(::glBindFramebuffer(GL_FRAMEBUFFER, 0));
     glsafe(::glDeleteRenderbuffers(1, &render_depth));
     if (render_tex_buffer != 0)
         glsafe(::glDeleteRenderbuffers(1, &render_tex_buffer));
     if (render_tex != 0)
         glsafe(::glDeleteTextures(1, &render_tex));
     glsafe(::glDeleteFramebuffers(1, &render_fbo));

    //if (!multisample)
    //    glsafe(::glDisable(GL_MULTISAMPLE));
    BOOST_LOG_TRIVIAL(info) << boost::format("render_calibration_thumbnail prepare: exit");
}

//BBS
void GCodeViewer::render_calibration_thumbnail(ThumbnailData& thumbnail_data, unsigned int w, unsigned int h, const ThumbnailsParams& thumbnail_params, PartPlateList& partplate_list, OpenGLManager& opengl_manager)
{
    // reset values and refresh render
    int       last_view_type_sel = m_view_type_sel;
    EViewType last_view_type     = m_view_type;
    unsigned int last_role_visibility_flags = m_extrusions.role_visibility_flags;
    // set color scheme to FilamentId
    for (int i = 0; i < view_type_items.size(); i++) {
        if (view_type_items[i] == EViewType::FilamentId) {
            m_view_type_sel = i;
            break;
        }
    }
    set_view_type(EViewType::FilamentId, false);
    // set m_layers_z_range to 0, 1;
    // To be safe, we include both layers here although layer 1 seems enough
    // layer 0: custom extrusions such as flow calibration etc.
    // layer 1: the real first layer of object
    std::array<unsigned int, 2> tmp_layers_z_range = m_layers_z_range;
    m_layers_z_range = {0, 1};
    // BBS exclude feature types
    m_extrusions.role_visibility_flags = m_extrusions.role_visibility_flags & ~(1 << erSkirt);
    m_extrusions.role_visibility_flags = m_extrusions.role_visibility_flags & ~(1 << erCustom);
    // BBS include feature types
    m_extrusions.role_visibility_flags = m_extrusions.role_visibility_flags | (1 << erWipeTower);
    m_extrusions.role_visibility_flags = m_extrusions.role_visibility_flags | (1 << erPerimeter);
    m_extrusions.role_visibility_flags = m_extrusions.role_visibility_flags | (1 << erExternalPerimeter);
    m_extrusions.role_visibility_flags = m_extrusions.role_visibility_flags | (1 << erOverhangPerimeter);
    m_extrusions.role_visibility_flags = m_extrusions.role_visibility_flags | (1 << erSolidInfill);
    m_extrusions.role_visibility_flags = m_extrusions.role_visibility_flags | (1 << erPenultimateInfill);  // NEOTKO_MULTIPASS_TAG
    m_extrusions.role_visibility_flags = m_extrusions.role_visibility_flags | (1 << erTopSolidInfill);
    m_extrusions.role_visibility_flags = m_extrusions.role_visibility_flags | (1 << erInternalInfill);
    m_extrusions.role_visibility_flags = m_extrusions.role_visibility_flags | (1 << erBottomSurface);

    refresh_render_paths(false, false);

    _render_calibration_thumbnail_framebuffer(thumbnail_data, w, h, thumbnail_params, partplate_list, opengl_manager);

    // restore values and refresh render
    // reset m_layers_z_range and view type
    m_view_type_sel = last_view_type_sel;
    set_view_type(last_view_type, false);
    m_layers_z_range = tmp_layers_z_range;
    m_extrusions.role_visibility_flags = last_role_visibility_flags;
    refresh_render_paths(false, false);
}

bool GCodeViewer::can_export_toolpaths() const
{
    return has_data() && m_buffers[buffer_id(EMoveType::Extrude)].render_primitive_type == TBuffer::ERenderPrimitiveType::Triangle;
}

void GCodeViewer::update_sequential_view_current(unsigned int first, unsigned int last)
{
    auto is_visible = [this](unsigned int id) {
        for (const TBuffer &buffer : m_buffers) {
            if (buffer.visible) {
                for (const Path &path : buffer.paths) {
                    if (path.sub_paths.front().first.s_id <= id && id <= path.sub_paths.back().last.s_id) return true;
                }
            }
        }
        return false;
    };

    const int first_diff = static_cast<int>(first) - static_cast<int>(m_sequential_view.last_current.first);
    const int last_diff  = static_cast<int>(last) - static_cast<int>(m_sequential_view.last_current.last);

    unsigned int new_first = first;
    unsigned int new_last  = last;

    if (m_sequential_view.skip_invisible_moves) {
        while (!is_visible(new_first)) {
            if (first_diff > 0)
                ++new_first;
            else
                --new_first;
        }

        while (!is_visible(new_last)) {
            if (last_diff > 0)
                ++new_last;
            else
                --new_last;
        }
    }

    m_sequential_view.current.first = new_first;
    m_sequential_view.current.last  = new_last;
    m_sequential_view.last_current  = m_sequential_view.current;
    // NEOTKO: DUEÑO UNICO de "hay limite inferior" y "a que extremo sigue el toolhead". Se fija aqui,
    // que es el unico punto por el que entra un cambio de rango, y lo leen refresh_render_paths(),
    // SequentialView::render() y update_marker_curr_move(). Consultar el slider por separado en cada
    // sitio se desincronizaria.
    // ⚠️ Con el tirador de inicio EN SU MINIMO no se limita nada: es lo que mantiene visibles todas las
    // capas inferiores (en gris) en el modo de capas apiladas. Solo al moverlo empieza a recortar.
    const bool first_limited = (m_moves_slider != nullptr && m_moves_slider->GetLowerValue() > m_moves_slider->GetMinValue());
    m_sequential_view.first_limited = first_limited;
    m_sequential_view.track_first   = first_limited && (m_moves_slider->GetSelection() == ssLower);

    refresh_render_paths(true, true);

    if (new_first != first || new_last != last) {
        update_moves_slider();
    }
}

void GCodeViewer::enable_moves_slider(bool enable) const
{
    bool render_as_disabled = !enable;
    if (m_moves_slider != nullptr && m_moves_slider->is_rendering_as_disabled() != render_as_disabled) {
        m_moves_slider->set_render_as_disabled(render_as_disabled);
        m_moves_slider->set_as_dirty();
    }
}

void GCodeViewer::update_moves_slider(bool set_to_max)
{
    const GCodeViewer::SequentialView &view = get_sequential_view();
    // this should not be needed, but it is here to try to prevent rambling crashes on Mac Asan
    if (view.endpoints.last < view.endpoints.first) return;

    std::vector<double> values(view.endpoints.last - view.endpoints.first + 1);
    std::vector<double> alternate_values(view.endpoints.last - view.endpoints.first + 1);
    unsigned int        count = 0;
    for (unsigned int i = view.endpoints.first; i <= view.endpoints.last; ++i) {
        values[count] = static_cast<double>(i + 1);
        if (view.gcode_ids[i] > 0) alternate_values[count] = static_cast<double>(view.gcode_ids[i]);
        ++count;
    }

    // NEOTKO: antes esto era GetActiveValue(), que devuelve el valor del tirador SELECCIONADO. Con el
    // slider de rango la seleccion puede estar en el tirador de inicio, y entonces la heuristica leia
    // el numero equivocado. La pregunta que se quiere hacer es siempre sobre el tirador de FIN.
    bool keep_min = m_moves_slider->GetHigherValue() == m_moves_slider->GetMinValue();

    m_moves_slider->SetSliderValues(values);
    m_moves_slider->SetSliderAlternateValues(alternate_values);
    m_moves_slider->SetMaxValue(view.endpoints.last - view.endpoints.first);
    m_moves_slider->SetSelectionSpan(view.current.first - view.endpoints.first, view.current.last - view.endpoints.first);
    if (set_to_max) {
        // NEOTKO: al re-slicear se vuelve al rango COMPLETO, asi que el tirador de inicio tambien se
        // resetea. Si no, un rango acotado de un slice anterior seguiria ocultando movimientos nuevos.
        // Se baja first_limited a la vez: si no, quedaria en true hasta el siguiente
        // update_sequential_view_current() y ese hueco basta para un frame de render recortado.
        m_moves_slider->SetLowerValue(m_moves_slider->GetMinValue());
        m_sequential_view.first_limited = false;
        m_sequential_view.track_first   = false;
        m_moves_slider->SetHigherValue(keep_min ? m_moves_slider->GetMinValue() : m_moves_slider->GetMaxValue());
    }
}

void GCodeViewer::update_layers_slider_mode()
{
    //    true  -> single-extruder printer profile OR
    //             multi-extruder printer profile , but whole model is printed by only one extruder
    //    false -> multi-extruder printer profile , and model is printed by several extruders
    bool one_extruder_printed_model = true;

    // extruder used for whole model for multi-extruder printer profile
    int only_extruder = -1;

    // BBS
    if (wxGetApp().filaments_cnt() > 1) {
        const ModelObjectPtrs &objects = wxGetApp().plater()->model().objects;

        // check if whole model uses just only one extruder
        if (!objects.empty()) {
            const int extruder = objects[0]->config.has("extruder") ? objects[0]->config.option("extruder")->getInt() : 0;

            auto is_one_extruder_printed_model = [objects, extruder]() {
                for (ModelObject *object : objects) {
                    if (object->config.has("extruder") && object->config.option("extruder")->getInt() != extruder) return false;

                    for (ModelVolume *volume : object->volumes)
                        if ((volume->config.has("extruder") && volume->config.option("extruder")->getInt() != extruder) || !volume->mmu_segmentation_facets.empty()) return false;

                    for (const auto &range : object->layer_config_ranges)
                        if (range.second.has("extruder") && range.second.option("extruder")->getInt() != extruder) return false;
                }
                return true;
            };

            if (is_one_extruder_printed_model())
                only_extruder = extruder;
            else
                one_extruder_printed_model = false;
        }
    }

    // TODO m_layers_slider->SetModeAndOnlyExtruder(one_extruder_printed_model, only_extruder);
}

void GCodeViewer::update_marker_curr_move() {
    if ((int)m_last_result_id != -1) {
        // NEOTKO: el marcador sigue al tirador que se esta manipulando (ver track_first, fijado en
        // update_sequential_view_current). Arrastrando el de inicio interesa donde EMPIEZA la ventana.
        const size_t tracked_id = m_sequential_view.track_first ? m_sequential_view.current.first : m_sequential_view.current.last;
        auto it = std::find_if(m_gcode_result->moves.begin(), m_gcode_result->moves.end(), [this, tracked_id](auto move) {
                if (tracked_id < m_sequential_view.gcode_ids.size()) {
                    return move.gcode_id == static_cast<uint64_t>(m_sequential_view.gcode_ids[tracked_id]);
                }
                return false;
            });
        if (it != m_gcode_result->moves.end())
            m_sequential_view.marker.update_curr_move(*it);
    }
}

bool GCodeViewer::is_toolpath_move_type_visible(EMoveType type) const
{
    size_t id = static_cast<size_t>(buffer_id(type));
    return (id < m_buffers.size()) ? m_buffers[id].visible : false;
}

void GCodeViewer::set_toolpath_move_type_visible(EMoveType type, bool visible)
{
    size_t id = static_cast<size_t>(buffer_id(type));
    if (id < m_buffers.size())
        m_buffers[id].visible = visible;
}

unsigned int GCodeViewer::get_options_visibility_flags() const
{
    auto set_flag = [](unsigned int flags, unsigned int flag, bool active) {
        return active ? (flags | (1 << flag)) : flags;
    };

    unsigned int flags = 0;
    flags = set_flag(flags, static_cast<unsigned int>(Preview::OptionType::Travel), is_toolpath_move_type_visible(EMoveType::Travel));
    flags = set_flag(flags, static_cast<unsigned int>(Preview::OptionType::Wipe), is_toolpath_move_type_visible(EMoveType::Wipe));
    flags = set_flag(flags, static_cast<unsigned int>(Preview::OptionType::Retractions), is_toolpath_move_type_visible(EMoveType::Retract));
    flags = set_flag(flags, static_cast<unsigned int>(Preview::OptionType::Unretractions), is_toolpath_move_type_visible(EMoveType::Unretract));
    flags = set_flag(flags, static_cast<unsigned int>(Preview::OptionType::Seams), is_toolpath_move_type_visible(EMoveType::Seam));
    flags = set_flag(flags, static_cast<unsigned int>(Preview::OptionType::ToolChanges), is_toolpath_move_type_visible(EMoveType::Tool_change));
    flags = set_flag(flags, static_cast<unsigned int>(Preview::OptionType::ColorChanges), is_toolpath_move_type_visible(EMoveType::Color_change));
    flags = set_flag(flags, static_cast<unsigned int>(Preview::OptionType::PausePrints), is_toolpath_move_type_visible(EMoveType::Pause_Print));
    flags = set_flag(flags, static_cast<unsigned int>(Preview::OptionType::CustomGCodes), is_toolpath_move_type_visible(EMoveType::Custom_GCode));
    flags = set_flag(flags, static_cast<unsigned int>(Preview::OptionType::Shells), m_shells.visible);
    flags = set_flag(flags, static_cast<unsigned int>(Preview::OptionType::ToolMarker), m_sequential_view.marker.is_visible());
    flags = set_flag(flags, static_cast<unsigned int>(Preview::OptionType::Legend), is_legend_enabled());
    return flags;
}

void GCodeViewer::set_options_visibility_from_flags(unsigned int flags)
{
    auto is_flag_set = [flags](unsigned int flag) {
        return (flags & (1 << flag)) != 0;
    };

    set_toolpath_move_type_visible(EMoveType::Travel, is_flag_set(static_cast<unsigned int>(Preview::OptionType::Travel)));
    set_toolpath_move_type_visible(EMoveType::Wipe, is_flag_set(static_cast<unsigned int>(Preview::OptionType::Wipe)));
    set_toolpath_move_type_visible(EMoveType::Retract, is_flag_set(static_cast<unsigned int>(Preview::OptionType::Retractions)));
    set_toolpath_move_type_visible(EMoveType::Unretract, is_flag_set(static_cast<unsigned int>(Preview::OptionType::Unretractions)));
    set_toolpath_move_type_visible(EMoveType::Seam, is_flag_set(static_cast<unsigned int>(Preview::OptionType::Seams)));
    set_toolpath_move_type_visible(EMoveType::Tool_change, is_flag_set(static_cast<unsigned int>(Preview::OptionType::ToolChanges)));
    set_toolpath_move_type_visible(EMoveType::Color_change, is_flag_set(static_cast<unsigned int>(Preview::OptionType::ColorChanges)));
    set_toolpath_move_type_visible(EMoveType::Pause_Print, is_flag_set(static_cast<unsigned int>(Preview::OptionType::PausePrints)));
    set_toolpath_move_type_visible(EMoveType::Custom_GCode, is_flag_set(static_cast<unsigned int>(Preview::OptionType::CustomGCodes)));
    m_shells.visible = is_flag_set(static_cast<unsigned int>(Preview::OptionType::Shells));
    m_sequential_view.marker.set_visible(is_flag_set(static_cast<unsigned int>(Preview::OptionType::ToolMarker)));
    enable_legend(is_flag_set(static_cast<unsigned int>(Preview::OptionType::Legend)));
}

void GCodeViewer::set_layers_z_range(const std::array<unsigned int, 2>& layers_z_range)
{
    bool keep_sequential_current_first = layers_z_range[0] >= m_layers_z_range[0];
    bool keep_sequential_current_last = layers_z_range[1] <= m_layers_z_range[1];
    m_layers_z_range = layers_z_range;
    refresh_render_paths(keep_sequential_current_first, keep_sequential_current_last);
    update_moves_slider(true);
}

void GCodeViewer::export_toolpaths_to_obj(const char* filename) const
{
    if (filename == nullptr)
        return;

    if (!has_data())
        return;

    wxBusyCursor busy;

    // the data needed is contained into the Extrude TBuffer
    const TBuffer& t_buffer = m_buffers[buffer_id(EMoveType::Extrude)];
    if (!t_buffer.has_data())
        return;

    if (t_buffer.render_primitive_type != TBuffer::ERenderPrimitiveType::Triangle)
        return;

    // collect color information to generate materials
    std::vector<ColorRGBA> colors;
    for (const RenderPath& path : t_buffer.render_paths) {
        colors.push_back(path.color);
    }
    sort_remove_duplicates(colors);

    // save materials file
    boost::filesystem::path mat_filename(filename);
    mat_filename.replace_extension("mtl");

    CNumericLocalesSetter locales_setter;

    FILE* fp = boost::nowide::fopen(mat_filename.string().c_str(), "w");
    if (fp == nullptr) {
        BOOST_LOG_TRIVIAL(error) << "GCodeViewer::export_toolpaths_to_obj: Couldn't open " << mat_filename.string().c_str() << " for writing";
        return;
    }

    fprintf(fp, "# G-Code Toolpaths Materials\n");
    fprintf(fp, "# Generated by %s-%s based on Slic3r\n", SLIC3R_APP_NAME, Snapmaker_VERSION);

    unsigned int colors_count = 1;
    for (const ColorRGBA& color : colors) {
        fprintf(fp, "\nnewmtl material_%d\n", colors_count++);
        fprintf(fp, "Ka 1 1 1\n");
        fprintf(fp, "Kd %g %g %g\n", color.r(), color.g(), color.b());
        fprintf(fp, "Ks 0 0 0\n");
    }

    fclose(fp);

    // save geometry file
    fp = boost::nowide::fopen(filename, "w");
    if (fp == nullptr) {
        BOOST_LOG_TRIVIAL(error) << "GCodeViewer::export_toolpaths_to_obj: Couldn't open " << filename << " for writing";
        return;
    }

    fprintf(fp, "# G-Code Toolpaths\n");
    fprintf(fp, "# Generated by %s-%s based on Slic3r\n", SLIC3R_APP_NAME, Snapmaker_VERSION);
    fprintf(fp, "\nmtllib ./%s\n", mat_filename.filename().string().c_str());

    const size_t floats_per_vertex = t_buffer.vertices.vertex_size_floats();

    std::vector<Vec3f> out_vertices;
    std::vector<Vec3f> out_normals;

    struct VerticesOffset
    {
        unsigned int vbo;
        size_t offset;
    };
    std::vector<VerticesOffset> vertices_offsets;
    vertices_offsets.push_back({ t_buffer.vertices.vbos.front(), 0 });

    // get vertices/normals data from vertex buffers on gpu
    for (size_t i = 0; i < t_buffer.vertices.vbos.size(); ++i) {
        const size_t floats_count = t_buffer.vertices.sizes[i] / sizeof(float);
        VertexBuffer vertices(floats_count);
        glsafe(::glBindBuffer(GL_ARRAY_BUFFER, t_buffer.vertices.vbos[i]));
        glsafe(::glGetBufferSubData(GL_ARRAY_BUFFER, 0, static_cast<GLsizeiptr>(t_buffer.vertices.sizes[i]), static_cast<void*>(vertices.data())));
        glsafe(::glBindBuffer(GL_ARRAY_BUFFER, 0));
        const size_t vertices_count = floats_count / floats_per_vertex;
        for (size_t j = 0; j < vertices_count; ++j) {
            const size_t base = j * floats_per_vertex;
            out_vertices.push_back({ vertices[base + 0], vertices[base + 1], vertices[base + 2] });
            out_normals.push_back({ vertices[base + 3], vertices[base + 4], vertices[base + 5] });
        }

        if (i < t_buffer.vertices.vbos.size() - 1)
            vertices_offsets.push_back({ t_buffer.vertices.vbos[i + 1], vertices_offsets.back().offset + vertices_count });
    }

    // save vertices to file
    fprintf(fp, "\n# vertices\n");
    for (const Vec3f& v : out_vertices) {
        fprintf(fp, "v %g %g %g\n", v.x(), v.y(), v.z());
    }

    // save normals to file
    fprintf(fp, "\n# normals\n");
    for (const Vec3f& n : out_normals) {
        fprintf(fp, "vn %g %g %g\n", n.x(), n.y(), n.z());
    }

    size_t i = 0;
    for (const ColorRGBA& color : colors) {
        // save material triangles to file
        fprintf(fp, "\nusemtl material_%zu\n", i + 1);
        fprintf(fp, "# triangles material %zu\n", i + 1);

        for (const RenderPath& render_path : t_buffer.render_paths) {
            if (render_path.color != color)
                continue;

            const IBuffer& ibuffer = t_buffer.indices[render_path.ibuffer_id];
            size_t vertices_offset = 0;
            for (size_t j = 0; j < vertices_offsets.size(); ++j) {
                const VerticesOffset& offset = vertices_offsets[j];
                if (offset.vbo == ibuffer.vbo) {
                    vertices_offset = offset.offset;
                    break;
                }
            }

            // get indices data from index buffer on gpu
            glsafe(::glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibuffer.ibo));
            for (size_t j = 0; j < render_path.sizes.size(); ++j) {
                IndexBuffer indices(render_path.sizes[j]);
                glsafe(::glGetBufferSubData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLintptr>(render_path.offsets[j]),
                    static_cast<GLsizeiptr>(render_path.sizes[j] * sizeof(IBufferType)), static_cast<void*>(indices.data())));

                const size_t triangles_count = render_path.sizes[j] / 3;
                for (size_t k = 0; k < triangles_count; ++k) {
                    const size_t base = k * 3;
                    const size_t v1 = 1 + static_cast<size_t>(indices[base + 0]) + vertices_offset;
                    const size_t v2 = 1 + static_cast<size_t>(indices[base + 1]) + vertices_offset;
                    const size_t v3 = 1 + static_cast<size_t>(indices[base + 2]) + vertices_offset;
                    if (v1 != v2)
                        // do not export dummy triangles
                        fprintf(fp, "f %zu//%zu %zu//%zu %zu//%zu\n", v1, v1, v2, v2, v3, v3);
                }
            }
            glsafe(::glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0));
        }
        ++i;
    }

    fclose(fp);
}

void GCodeViewer::load_toolpaths(const GCodeProcessorResult& gcode_result, const BuildVolume& build_volume, const std::vector<BoundingBoxf3>& exclude_bounding_box)
{
    // max index buffer size, in bytes
    static const size_t IBUFFER_THRESHOLD_BYTES = 64 * 1024 * 1024;

    //BOOST_LOG_TRIVIAL(info) << __FUNCTION__<< boost::format(",build_volume center{%1%, %2%}, moves count %3%\n")%build_volume.bed_center().x() % build_volume.bed_center().y() %gcode_result.moves.size();
    auto log_memory_usage = [this](const std::string& label, const std::vector<MultiVertexBuffer>& vertices, const std::vector<MultiIndexBuffer>& indices) {
        int64_t vertices_size = 0;
        for (const MultiVertexBuffer& buffers : vertices) {
            for (const VertexBuffer& buffer : buffers) {
                vertices_size += SLIC3R_STDVEC_MEMSIZE(buffer, float);
            }
            //BOOST_LOG_TRIVIAL(info) << __FUNCTION__<< boost::format("vertices count %1%\n")%buffers.size();
        }
        int64_t indices_size = 0;
        for (const MultiIndexBuffer& buffers : indices) {
            for (const IndexBuffer& buffer : buffers) {
                indices_size += SLIC3R_STDVEC_MEMSIZE(buffer, IBufferType);
            }
            //BOOST_LOG_TRIVIAL(info) << __FUNCTION__<< boost::format("indices count %1%\n")%buffers.size();
        }
        log_memory_used(label, vertices_size + indices_size);
    };

    // format data into the buffers to be rendered as lines
    auto add_vertices_as_line = [](const GCodeProcessorResult::MoveVertex& prev, const GCodeProcessorResult::MoveVertex& curr, VertexBuffer& vertices) {
        auto add_vertex = [&vertices](const Vec3f& position) {
            // add position
            vertices.push_back(position.x());
            vertices.push_back(position.y());
            vertices.push_back(position.z());
        };
        // x component of the normal to the current segment (the normal is parallel to the XY plane)
        //BBS: Has modified a lot for this function to support arc move
        size_t loop_num = curr.is_arc_move_with_interpolation_points() ? curr.interpolation_points.size() : 0;
        for (size_t i = 0; i < loop_num + 1; i++) {
            const Vec3f &previous = (i == 0? prev.position : curr.interpolation_points[i-1]);
            const Vec3f &current = (i == loop_num? curr.position : curr.interpolation_points[i]);
            // add previous vertex
            add_vertex(previous);
            // add current vertex
            add_vertex(current);
        }
    };
    //BBS: modify a lot to support arc travel
    auto add_indices_as_line = [](const GCodeProcessorResult::MoveVertex& prev, const GCodeProcessorResult::MoveVertex& curr, TBuffer& buffer,
        size_t& vbuffer_size, unsigned int ibuffer_id, IndexBuffer& indices, size_t move_id) {

            if (buffer.paths.empty() || prev.type != curr.type || !buffer.paths.back().matches(curr)) {
                buffer.add_path(curr, ibuffer_id, indices.size(), move_id - 1);
                buffer.paths.back().sub_paths.front().first.position = prev.position;
            }

            Path& last_path = buffer.paths.back();
            size_t loop_num = curr.is_arc_move_with_interpolation_points() ? curr.interpolation_points.size() : 0;
            for (size_t i = 0; i < loop_num + 1; i++) {
                //BBS: add previous index
                indices.push_back(static_cast<IBufferType>(indices.size()));
                //BBS: add current index
                indices.push_back(static_cast<IBufferType>(indices.size()));
                vbuffer_size += buffer.max_vertices_per_segment();
            }
            last_path.sub_paths.back().last = { ibuffer_id, indices.size() - 1, move_id, curr.position };
    };

    // format data into the buffers to be rendered as solid.
    auto add_vertices_as_solid = [](const GCodeProcessorResult::MoveVertex& prev, const GCodeProcessorResult::MoveVertex& curr, TBuffer& buffer, unsigned int vbuffer_id, VertexBuffer& vertices, size_t move_id) {
        auto store_vertex = [](VertexBuffer& vertices, const Vec3f& position, const Vec3f& normal) {
            // append position
            vertices.push_back(position.x());
            vertices.push_back(position.y());
            vertices.push_back(position.z());
            // append normal
            vertices.push_back(normal.x());
            vertices.push_back(normal.y());
            vertices.push_back(normal.z());
        };

        if (buffer.paths.empty() || prev.type != curr.type || !buffer.paths.back().matches(curr)) {
            buffer.add_path(curr, vbuffer_id, vertices.size(), move_id - 1);
            buffer.paths.back().sub_paths.back().first.position = prev.position;
        }

        Path& last_path = buffer.paths.back();
        //BBS: Has modified a lot for this function to support arc move
        size_t loop_num = curr.is_arc_move_with_interpolation_points() ? curr.interpolation_points.size() : 0;
        for (size_t i = 0; i < loop_num + 1; i++) {
            const Vec3f &prev_position = (i == 0? prev.position : curr.interpolation_points[i-1]);
            const Vec3f &curr_position = (i == loop_num? curr.position : curr.interpolation_points[i]);

            const Vec3f dir = (curr_position - prev_position).normalized();
            const Vec3f right = Vec3f(dir.y(), -dir.x(), 0.0f).normalized();
            const Vec3f left = -right;
            const Vec3f up = right.cross(dir);
            const Vec3f down = -up;
            const float half_width = 0.5f * last_path.width;
            const float half_height = 0.5f * last_path.height;
            const Vec3f prev_pos = prev_position - half_height * up;
            const Vec3f curr_pos = curr_position - half_height * up;
            const Vec3f d_up = half_height * up;
            const Vec3f d_down = -half_height * up;
            const Vec3f d_right = half_width * right;
            const Vec3f d_left = -half_width * right;

            if ((last_path.vertices_count() == 1 || vertices.empty()) && i == 0) {
                store_vertex(vertices, prev_pos + d_up, up);
                store_vertex(vertices, prev_pos + d_right, right);
                store_vertex(vertices, prev_pos + d_down, down);
                store_vertex(vertices, prev_pos + d_left, left);
            } else {
                store_vertex(vertices, prev_pos + d_right, right);
                store_vertex(vertices, prev_pos + d_left, left);
            }

            store_vertex(vertices, curr_pos + d_up, up);
            store_vertex(vertices, curr_pos + d_right, right);
            store_vertex(vertices, curr_pos + d_down, down);
            store_vertex(vertices, curr_pos + d_left, left);
        }

        last_path.sub_paths.back().last = { vbuffer_id, vertices.size(), move_id, curr.position };
    };
    auto add_indices_as_solid = [&](const GCodeProcessorResult::MoveVertex& prev, const GCodeProcessorResult::MoveVertex& curr, const GCodeProcessorResult::MoveVertex* next,
        TBuffer& buffer, size_t& vbuffer_size, unsigned int ibuffer_id, IndexBuffer& indices, size_t move_id) {
            static Vec3f prev_dir;
            static Vec3f prev_up;
            static float sq_prev_length;
            auto store_triangle = [](IndexBuffer& indices, IBufferType i1, IBufferType i2, IBufferType i3) {
                indices.push_back(i1);
                indices.push_back(i2);
                indices.push_back(i3);
            };
            auto append_dummy_cap = [store_triangle](IndexBuffer& indices, IBufferType id) {
                store_triangle(indices, id, id, id);
                store_triangle(indices, id, id, id);
            };
            auto convert_vertices_offset = [](size_t vbuffer_size, const std::array<int, 8>& v_offsets) {
                std::array<IBufferType, 8> ret = {
                    static_cast<IBufferType>(static_cast<int>(vbuffer_size) + v_offsets[0]),
                    static_cast<IBufferType>(static_cast<int>(vbuffer_size) + v_offsets[1]),
                    static_cast<IBufferType>(static_cast<int>(vbuffer_size) + v_offsets[2]),
                    static_cast<IBufferType>(static_cast<int>(vbuffer_size) + v_offsets[3]),
                    static_cast<IBufferType>(static_cast<int>(vbuffer_size) + v_offsets[4]),
                    static_cast<IBufferType>(static_cast<int>(vbuffer_size) + v_offsets[5]),
                    static_cast<IBufferType>(static_cast<int>(vbuffer_size) + v_offsets[6]),
                    static_cast<IBufferType>(static_cast<int>(vbuffer_size) + v_offsets[7])
                };
                return ret;
            };
            auto append_starting_cap_triangles = [&](IndexBuffer& indices, const std::array<IBufferType, 8>& v_offsets) {
                store_triangle(indices, v_offsets[0], v_offsets[2], v_offsets[1]);
                store_triangle(indices, v_offsets[0], v_offsets[3], v_offsets[2]);
            };
            auto append_stem_triangles = [&](IndexBuffer& indices, const std::array<IBufferType, 8>& v_offsets) {
                store_triangle(indices, v_offsets[0], v_offsets[1], v_offsets[4]);
                store_triangle(indices, v_offsets[1], v_offsets[5], v_offsets[4]);
                store_triangle(indices, v_offsets[1], v_offsets[2], v_offsets[5]);
                store_triangle(indices, v_offsets[2], v_offsets[6], v_offsets[5]);
                store_triangle(indices, v_offsets[2], v_offsets[3], v_offsets[6]);
                store_triangle(indices, v_offsets[3], v_offsets[7], v_offsets[6]);
                store_triangle(indices, v_offsets[3], v_offsets[0], v_offsets[7]);
                store_triangle(indices, v_offsets[0], v_offsets[4], v_offsets[7]);
            };
            auto append_ending_cap_triangles = [&](IndexBuffer& indices, const std::array<IBufferType, 8>& v_offsets) {
                store_triangle(indices, v_offsets[4], v_offsets[6], v_offsets[7]);
                store_triangle(indices, v_offsets[4], v_offsets[5], v_offsets[6]);
            };

            if (buffer.paths.empty() || prev.type != curr.type || !buffer.paths.back().matches(curr)) {
                buffer.add_path(curr, ibuffer_id, indices.size(), move_id - 1);
                buffer.paths.back().sub_paths.back().first.position = prev.position;
            }

            Path& last_path = buffer.paths.back();
            bool is_first_segment = (last_path.vertices_count() == 1);
            //BBS: has modified a lot for this function to support arc move
            std::array<IBufferType, 8> first_seg_v_offsets = convert_vertices_offset(vbuffer_size, { 0, 1, 2, 3, 4, 5, 6, 7 });
            std::array<IBufferType, 8> non_first_seg_v_offsets = convert_vertices_offset(vbuffer_size, { -4, 0, -2, 1, 2, 3, 4, 5 });

            size_t loop_num = curr.is_arc_move_with_interpolation_points() ? curr.interpolation_points.size() : 0;
            for (size_t i = 0; i < loop_num + 1; i++) {
                const Vec3f &prev_position = (i == 0? prev.position : curr.interpolation_points[i-1]);
                const Vec3f &curr_position = (i == loop_num? curr.position : curr.interpolation_points[i]);

                const Vec3f dir = (curr_position - prev_position).normalized();
                const Vec3f right = Vec3f(dir.y(), -dir.x(), 0.0f).normalized();
                const Vec3f up = right.cross(dir);
                const float sq_length = (curr_position - prev_position).squaredNorm();

                // NEOTKO_REALCOLOR_TAG s251 (Fase 0 del brillo anisótropo): acumula el EJE de este
                // segmento en el Path que lo contiene. El porqué del ángulo duplicado y de la
                // confianza está en la nota larga de Path::bead_axis_acc (GCodeViewer.hpp).
                //
                // 🚨 VA EN LA PASADA DE ÍNDICES, NO EN LA DE VÉRTICES, aunque add_vertices_as_solid
                // calcule exactamente el mismo `dir` unas líneas más arriba en el fichero y parezca
                // el sitio natural. Los Paths que se construyen durante la extracción de vértices se
                // TIRAN enteros justo después ("paths may have been filled while extracting
                // vertices, so reset them" — el buffer.paths.clear() de más abajo) y se vuelven a
                // construir aquí. Acumular allí sería trabajo perfectamente correcto y
                // perfectamente perdido, y el síntoma habría sido confianza 0 en todas partes: o
                // sea el efecto simplemente apagado, sin ningún error a la vista.
                //
                // Se hace dentro del bucle de segmentos y no en una pasada aparte porque este es el
                // único punto donde el segmento y su Path están juntos. Reconstruirlo después
                // obligaría a mapear s_id → índice en gcode_result.moves, y ese mapeo NO es la
                // identidad: los movimientos Seam se descuentan (ver `seams_count` al final de
                // load_toolpaths). Un off-by-N silencioso esperando a pasar.
                {
                    const float dx = curr_position.x() - prev_position.x();
                    const float dy = curr_position.y() - prev_position.y();
                    const float len_xy = std::sqrt(dx * dx + dy * dy);
                    if (len_xy > 1e-6f) {
                        const float ux = dx / len_xy;
                        const float uy = dy / len_xy;
                        // (cos 2θ, sin 2θ) sin trigonometría, ponderado por la longitud XY del
                        // segmento — así los micro-segmentos de una esquina redondeada no pesan
                        // como una scanline entera, y un movimiento puramente vertical aporta 0.
                        last_path.bead_axis_acc += Vec3f(len_xy * (ux * ux - uy * uy),
                                                         len_xy * (2.0f * ux * uy),
                                                         len_xy);
                    }
                }

                if ((is_first_segment || vbuffer_size == 0) && i == 0) {
                    if (is_first_segment && i == 0)
                        // starting cap triangles
                        append_starting_cap_triangles(indices, first_seg_v_offsets);
                    // dummy triangles outer corner cap
                    append_dummy_cap(indices, vbuffer_size);
                    // stem triangles
                    append_stem_triangles(indices, first_seg_v_offsets);

                    vbuffer_size += 8;
                } else {
                    float displacement = 0.0f;
                    float cos_dir = prev_dir.dot(dir);
                    if (cos_dir > -0.9998477f) {
                        // if the angle between adjacent segments is smaller than 179 degrees
                        const Vec3f med_dir = (prev_dir + dir).normalized();
                        const float half_width = 0.5f * last_path.width;
                        displacement = half_width * ::tan(::acos(std::clamp(dir.dot(med_dir), -1.0f, 1.0f)));
                    }

                    float sq_displacement = sqr(displacement);
                    bool can_displace = displacement > 0.0f && sq_displacement < sq_prev_length&& sq_displacement < sq_length;

                    bool is_right_turn = prev_up.dot(prev_dir.cross(dir)) <= 0.0f;
                    // whether the angle between adjacent segments is greater than 45 degrees
                    bool is_sharp = cos_dir < 0.7071068f;

                    bool right_displaced = false;
                    bool left_displaced = false;

                    if (!is_sharp && can_displace) {
                        if (is_right_turn)
                            left_displaced = true;
                        else
                            right_displaced = true;
                    }

                    // triangles outer corner cap
                    if (is_right_turn) {
                        if (left_displaced)
                            // dummy triangles
                            append_dummy_cap(indices, vbuffer_size);
                        else {
                            store_triangle(indices, vbuffer_size - 4, vbuffer_size + 1, vbuffer_size - 1);
                            store_triangle(indices, vbuffer_size + 1, vbuffer_size - 2, vbuffer_size - 1);
                        }
                    }
                    else {
                        if (right_displaced)
                            // dummy triangles
                            append_dummy_cap(indices, vbuffer_size);
                        else {
                            store_triangle(indices, vbuffer_size - 4, vbuffer_size - 3, vbuffer_size + 0);
                            store_triangle(indices, vbuffer_size - 3, vbuffer_size - 2, vbuffer_size + 0);
                        }
                    }
                    // stem triangles
                    non_first_seg_v_offsets = convert_vertices_offset(vbuffer_size, { -4, 0, -2, 1, 2, 3, 4, 5 });
                    append_stem_triangles(indices, non_first_seg_v_offsets);
                    vbuffer_size += 6;
                }
                prev_dir = dir;
                prev_up = up;
                sq_prev_length = sq_length;
            }

            if (next != nullptr && (curr.type != next->type || !last_path.matches(*next)))
                // ending cap triangles
                append_ending_cap_triangles(indices, (is_first_segment && !curr.is_arc_move_with_interpolation_points()) ? first_seg_v_offsets : non_first_seg_v_offsets);

            last_path.sub_paths.back().last = { ibuffer_id, indices.size() - 1, move_id, curr.position };
    };

    // format data into the buffers to be rendered as instanced model
    auto add_model_instance = [](const GCodeProcessorResult::MoveVertex& curr, InstanceBuffer& instances, InstanceIdBuffer& instances_ids, size_t move_id) {
        // append position
        instances.push_back(curr.position.x());
        instances.push_back(curr.position.y());
        instances.push_back(curr.position.z());
        // append width
        instances.push_back(curr.width);
        // append height
        instances.push_back(curr.height);

        // append id
        instances_ids.push_back(move_id);
    };

    // format data into the buffers to be rendered as batched model
    auto add_vertices_as_model_batch = [](const GCodeProcessorResult::MoveVertex& curr, const GLModel::Geometry& data, VertexBuffer& vertices, InstanceBuffer& instances, InstanceIdBuffer& instances_ids, size_t move_id) {
        const double width = static_cast<double>(1.5f * curr.width);
        const double height = static_cast<double>(1.5f * curr.height);

        const Transform3d trafo = Geometry::assemble_transform((curr.position - 0.5f * curr.height * Vec3f::UnitZ()).cast<double>(), Vec3d::Zero(), { width, width, height });
        const Eigen::Matrix<double, 3, 3, Eigen::DontAlign> normal_matrix = trafo.matrix().template block<3, 3>(0, 0).inverse().transpose();

        // append vertices
        const size_t vertices_count = data.vertices_count();
        for (size_t i = 0; i < vertices_count; ++i) {
            // append position
            const Vec3d position = trafo * data.extract_position_3(i).cast<double>();
            vertices.push_back(float(position.x()));
            vertices.push_back(float(position.y()));
            vertices.push_back(float(position.z()));

            // append normal
            const Vec3d normal = normal_matrix * data.extract_normal_3(i).cast<double>();
            vertices.push_back(float(normal.x()));
            vertices.push_back(float(normal.y()));
            vertices.push_back(float(normal.z()));
        }

        // append instance position
        instances.push_back(curr.position.x());
        instances.push_back(curr.position.y());
        instances.push_back(curr.position.z());
        // append instance id
        instances_ids.push_back(move_id);
    };

    auto add_indices_as_model_batch = [](const GLModel::Geometry& data, IndexBuffer& indices, IBufferType base_index) {
        const size_t indices_count = data.indices_count();
        for (size_t i = 0; i < indices_count; ++i) {
            indices.push_back(static_cast<IBufferType>(data.extract_index(i) + base_index));
        }
    };

#if ENABLE_GCODE_VIEWER_STATISTICS
    auto start_time = std::chrono::high_resolution_clock::now();
    m_statistics.results_size = SLIC3R_STDVEC_MEMSIZE(gcode_result.moves, GCodeProcessorResult::MoveVertex);
    m_statistics.results_time = gcode_result.time;
#endif // ENABLE_GCODE_VIEWER_STATISTICS

    m_moves_count = gcode_result.moves.size();
   if (m_moves_count == 0)
       return;

   m_extruders_count = gcode_result.extruders_count;

    unsigned int progress_count = 0;
    static const unsigned int progress_threshold = 1000;
    //BBS: add only gcode mode
    ProgressDialog *          progress_dialog    = m_only_gcode_in_preview ?
        new ProgressDialog(_L("Loading G-code"), "...",
            100, wxGetApp().mainframe, wxPD_AUTO_HIDE | wxPD_APP_MODAL) : nullptr;

    wxBusyCursor busy;

    //BBS: use convex_hull for toolpath outside check
    Points pts;

    // extract approximate paths bounding box from result
    //BBS: add only gcode mode
    for (const GCodeProcessorResult::MoveVertex& move : gcode_result.moves) {
        //if (wxGetApp().is_gcode_viewer()) {
        //if (m_only_gcode_in_preview) {
            // for the gcode viewer we need to take in account all moves to correctly size the printbed
        //    m_paths_bounding_box.merge(move.position.cast<double>());
        //}
        //else {
            if (move.type == EMoveType::Extrude && move.extrusion_role != erCustom && move.width != 0.0f && move.height != 0.0f) {
                m_paths_bounding_box.merge(move.position.cast<double>());
                //BBS: use convex_hull for toolpath outside check
                pts.emplace_back(Point(scale_(move.position.x()), scale_(move.position.y())));
            }
        //}
    }

    // BBS: also merge the point on arc to bounding box
    for (const GCodeProcessorResult::MoveVertex& move : gcode_result.moves) {
        // continue if not arc path
        if (!move.is_arc_move_with_interpolation_points())
            continue;

        //if (wxGetApp().is_gcode_viewer())
        //if (m_only_gcode_in_preview)
        //    for (int i = 0; i < move.interpolation_points.size(); i++)
        //        m_paths_bounding_box.merge(move.interpolation_points[i].cast<double>());
        //else {
            if (move.type == EMoveType::Extrude && move.width != 0.0f && move.height != 0.0f)
                for (int i = 0; i < move.interpolation_points.size(); i++) {
                    m_paths_bounding_box.merge(move.interpolation_points[i].cast<double>());
                    //BBS: use convex_hull for toolpath outside check
                    pts.emplace_back(Point(scale_(move.interpolation_points[i].x()), scale_(move.interpolation_points[i].y())));
                }
        //}
    }

    // set approximate max bounding box (take in account also the tool marker)
    m_max_bounding_box = m_paths_bounding_box;
    m_max_bounding_box.merge(m_paths_bounding_box.max + m_sequential_view.marker.get_bounding_box().size().z() * Vec3d::UnitZ());

    BOOST_LOG_TRIVIAL(info) << __FUNCTION__<< boost::format(",m_paths_bounding_box {%1%, %2%}-{%3%, %4%}\n")
        %m_paths_bounding_box.min.x() %m_paths_bounding_box.min.y() %m_paths_bounding_box.max.x() %m_paths_bounding_box.max.y();

    //if (wxGetApp().is_editor())
    {
        //BBS: use convex_hull for toolpath outside check
        m_contained_in_bed = build_volume.all_paths_inside(gcode_result, m_paths_bounding_box);
        if (m_contained_in_bed) {
            //PartPlateList& partplate_list = wxGetApp().plater()->get_partplate_list();
            //PartPlate* plate = partplate_list.get_curr_plate();
            //const std::vector<BoundingBoxf3>& exclude_bounding_box = plate->get_exclude_areas();
            if (exclude_bounding_box.size() > 0)
            {
                int index;
                Slic3r::Polygon convex_hull_2d = Slic3r::Geometry::convex_hull(std::move(pts));
                for (index = 0; index < exclude_bounding_box.size(); index ++)
                {
                    Slic3r::Polygon p = exclude_bounding_box[index].polygon(true);  // instance convex hull is scaled, so we need to scale here
                    if (intersection({ p }, { convex_hull_2d }).empty() == false)
                    {
                        m_contained_in_bed = false;
                        break;
                    }
                }
            }
        }
        (const_cast<GCodeProcessorResult&>(gcode_result)).toolpath_outside = !m_contained_in_bed;
    }

    m_sequential_view.gcode_ids.clear();
    for (size_t i = 0; i < gcode_result.moves.size(); ++i) {
        const GCodeProcessorResult::MoveVertex& move = gcode_result.moves[i];
        if (move.type != EMoveType::Seam)
            m_sequential_view.gcode_ids.push_back(move.gcode_id);
    }
    BOOST_LOG_TRIVIAL(info) << __FUNCTION__<< boost::format(",m_contained_in_bed %1%\n")%m_contained_in_bed;

    std::vector<MultiVertexBuffer> vertices(m_buffers.size());
    std::vector<MultiIndexBuffer> indices(m_buffers.size());
    std::vector<InstanceBuffer> instances(m_buffers.size());
    std::vector<InstanceIdBuffer> instances_ids(m_buffers.size());
    std::vector<InstancesOffsets> instances_offsets(m_buffers.size());
    std::vector<float> options_zs;

    size_t seams_count = 0;
    std::vector<size_t> biased_seams_ids;

    // toolpaths data -> extract vertices from result
    for (size_t i = 0; i < m_moves_count; ++i) {
        const GCodeProcessorResult::MoveVertex& curr = gcode_result.moves[i];
        if (curr.type == EMoveType::Seam) {
            ++seams_count;
            biased_seams_ids.push_back(i - biased_seams_ids.size() - 1);
        }

        size_t move_id = i - seams_count;

        // skip first vertex
        if (i == 0)
            continue;

        const GCodeProcessorResult::MoveVertex& prev = gcode_result.moves[i - 1];

        // update progress dialog
        ++progress_count;
        // Upstream Snapmaker #753 (785c690f47): sin mainframe el dialogo de progreso ya no tiene
        // padre valido y Update()/Fit() revientan al cerrar o recrear la GUI a mitad de carga.
        if (progress_dialog != nullptr && progress_count % progress_threshold == 0 && wxGetApp().mainframe != nullptr) {
            progress_dialog->Update(int(100.0f * float(i) / (2.0f * float(m_moves_count))),
                _L("Generating geometry vertex data") + ": " + wxNumberFormatter::ToString(100.0 * double(i) / double(m_moves_count), 0, wxNumberFormatter::Style_None) + "%");
            progress_dialog->Fit();
            progress_count = 0;
        }

        const unsigned char id = buffer_id(curr.type);
        TBuffer& t_buffer = m_buffers[id];
        MultiVertexBuffer& v_multibuffer = vertices[id];
        InstanceBuffer& inst_buffer = instances[id];
        InstanceIdBuffer& inst_id_buffer = instances_ids[id];
        InstancesOffsets& inst_offsets = instances_offsets[id];

        /*if (i%1000 == 1) {
            BOOST_LOG_TRIVIAL(info) << __FUNCTION__ << boost::format(":i=%1%, buffer_id %2% render_type %3%, gcode_id %4%\n")
                %i %(int)id %(int)t_buffer.render_primitive_type %curr.gcode_id;
        }*/

        // ensure there is at least one vertex buffer
        if (v_multibuffer.empty())
            v_multibuffer.push_back(VertexBuffer());

        // if adding the vertices for the current segment exceeds the threshold size of the current vertex buffer
        // add another vertex buffer
        // BBS: get the point number and then judge whether the remaining buffer is enough
        size_t points_num = curr.is_arc_move_with_interpolation_points() ? curr.interpolation_points.size() + 1 : 1;
        size_t vertices_size_to_add = (t_buffer.render_primitive_type == TBuffer::ERenderPrimitiveType::BatchedModel) ? t_buffer.model.data.vertices_size_bytes() : points_num * t_buffer.max_vertices_per_segment_size_bytes();
        if (v_multibuffer.back().size() * sizeof(float) > t_buffer.vertices.max_size_bytes() - vertices_size_to_add) {
            v_multibuffer.push_back(VertexBuffer());
            if (t_buffer.render_primitive_type == TBuffer::ERenderPrimitiveType::Triangle) {
                Path& last_path = t_buffer.paths.back();
                if (prev.type == curr.type && last_path.matches(curr))
                    last_path.add_sub_path(prev, static_cast<unsigned int>(v_multibuffer.size()) - 1, 0, move_id - 1);
            }
        }

        VertexBuffer& v_buffer = v_multibuffer.back();

        switch (t_buffer.render_primitive_type)
        {
        case TBuffer::ERenderPrimitiveType::Line:     { add_vertices_as_line(prev, curr, v_buffer); break; }
        case TBuffer::ERenderPrimitiveType::Triangle: { add_vertices_as_solid(prev, curr, t_buffer, static_cast<unsigned int>(v_multibuffer.size()) - 1, v_buffer, move_id); break; }
        case TBuffer::ERenderPrimitiveType::InstancedModel:
        {
            add_model_instance(curr, inst_buffer, inst_id_buffer, move_id);
            inst_offsets.push_back(prev.position - curr.position);
#if ENABLE_GCODE_VIEWER_STATISTICS
            ++m_statistics.instances_count;
#endif // ENABLE_GCODE_VIEWER_STATISTICS
            break;
        }
        case TBuffer::ERenderPrimitiveType::BatchedModel:
        {
            add_vertices_as_model_batch(curr, t_buffer.model.data, v_buffer, inst_buffer, inst_id_buffer, move_id);
            inst_offsets.push_back(prev.position - curr.position);
#if ENABLE_GCODE_VIEWER_STATISTICS
            ++m_statistics.batched_count;
#endif // ENABLE_GCODE_VIEWER_STATISTICS
            break;
        }
        }

        // collect options zs for later use
        if (curr.type == EMoveType::Pause_Print || curr.type == EMoveType::Custom_GCode) {
            const float* const last_z = options_zs.empty() ? nullptr : &options_zs.back();
            if (last_z == nullptr || curr.position[2] < *last_z - EPSILON || *last_z + EPSILON < curr.position[2])
                options_zs.emplace_back(curr.position[2]);
        }
    }

    /*for (size_t b = 0; b < vertices.size(); ++b) {
        MultiVertexBuffer& v_multibuffer = vertices[b];
        BOOST_LOG_TRIVIAL(info) << __FUNCTION__ << boost::format(":b=%1%, vertex buffer count %2%\n")
            %b %v_multibuffer.size();
    }*/
    auto extract_move_id = [&biased_seams_ids](size_t id) {
        size_t new_id = size_t(-1);
        auto it = std::lower_bound(biased_seams_ids.begin(), biased_seams_ids.end(), id);
        if (it == biased_seams_ids.end())
            new_id = id + biased_seams_ids.size();
        else {
            if (it == biased_seams_ids.begin() && *it < id)
                new_id = id;
            else if (it != biased_seams_ids.begin())
                new_id = id + std::distance(biased_seams_ids.begin(), it);
        }
        return (new_id == size_t(-1)) ? id : new_id;
    };
    //BBS: generate map from ssid to move id in advance to reduce computation
    m_ssid_to_moveid_map.clear();
    // Upstream Snapmaker #722 (f94b10af1f). Tope defensivo: si m_moves_count llegara a ser menor
    // que el numero de costuras (p.ej. puesto a 0 por un reset() reentrante), esta resta sin signo
    // da la vuelta hasta ~SIZE_MAX y reserve() lanza std::length_error. Hoy la guardia m_loading ya
    // lo impide; esto lo deja a salvo pase lo que pase.
    const size_t ssid_count = (m_moves_count > biased_seams_ids.size()) ? (m_moves_count - biased_seams_ids.size()) : 0;
    m_ssid_to_moveid_map.reserve(ssid_count);
    if (ssid_count == 0 && m_moves_count > 0) {
        BOOST_LOG_TRIVIAL(warning) << __FUNCTION__
            << boost::format(": reentrancy detected -- m_moves_count=%1% biased_seams=%2% moves.size=%3%")
                   % m_moves_count % biased_seams_ids.size() % gcode_result.moves.size();
    }
    for (size_t i = 0; i < ssid_count; i++)
        m_ssid_to_moveid_map.push_back(extract_move_id(i));

    //BBS: smooth toolpaths corners for the given TBuffer using triangles
    auto smooth_triangle_toolpaths_corners = [&gcode_result, this](const TBuffer& t_buffer, MultiVertexBuffer& v_multibuffer) {
        auto extract_position_at = [](const VertexBuffer& vertices, size_t offset) {
            return Vec3f(vertices[offset + 0], vertices[offset + 1], vertices[offset + 2]);
        };
        auto update_position_at = [](VertexBuffer& vertices, size_t offset, const Vec3f& position) {
            vertices[offset + 0] = position.x();
            vertices[offset + 1] = position.y();
            vertices[offset + 2] = position.z();
        };
        auto match_right_vertices_with_internal_point = [&](const Path::Sub_Path& prev_sub_path, const Path::Sub_Path& next_sub_path,
            size_t curr_s_id, bool is_internal_point, size_t interpolation_point_id, size_t vertex_size_floats, const Vec3f& displacement_vec) {
            if (&prev_sub_path == &next_sub_path || is_internal_point) { // previous and next segment are both contained into to the same vertex buffer
                VertexBuffer& vbuffer = v_multibuffer[prev_sub_path.first.b_id];
                // offset into the vertex buffer of the next segment 1st vertex
                size_t temp_offset = prev_sub_path.last.s_id - curr_s_id;
                for (size_t i = prev_sub_path.last.s_id; i > curr_s_id; i--) {
                    size_t move_id = m_ssid_to_moveid_map[i];
                    temp_offset += (gcode_result.moves[move_id].is_arc_move() ? gcode_result.moves[move_id].interpolation_points.size() : 0);
                }
                if (is_internal_point) {
                    size_t move_id = m_ssid_to_moveid_map[curr_s_id];
                    temp_offset += (gcode_result.moves[move_id].interpolation_points.size() - interpolation_point_id);
                }
                const size_t next_1st_offset = temp_offset * 6 * vertex_size_floats;
                // offset into the vertex buffer of the right vertex of the previous segment
                const size_t prev_right_offset = prev_sub_path.last.i_id - next_1st_offset - 3 * vertex_size_floats;
                // new position of the right vertices
                const Vec3f shared_vertex = extract_position_at(vbuffer, prev_right_offset) + displacement_vec;
                // update previous segment
                update_position_at(vbuffer, prev_right_offset, shared_vertex);
                // offset into the vertex buffer of the right vertex of the next segment
                const size_t next_right_offset = prev_sub_path.last.i_id - next_1st_offset;
                // update next segment
                update_position_at(vbuffer, next_right_offset, shared_vertex);
            }
            else { // previous and next segment are contained into different vertex buffers
                VertexBuffer& prev_vbuffer = v_multibuffer[prev_sub_path.first.b_id];
                VertexBuffer& next_vbuffer = v_multibuffer[next_sub_path.first.b_id];
                // offset into the previous vertex buffer of the right vertex of the previous segment
                const size_t prev_right_offset = prev_sub_path.last.i_id - 3 * vertex_size_floats;
                // new position of the right vertices
                const Vec3f shared_vertex = extract_position_at(prev_vbuffer, prev_right_offset) + displacement_vec;
                // update previous segment
                update_position_at(prev_vbuffer, prev_right_offset, shared_vertex);
                // offset into the next vertex buffer of the right vertex of the next segment
                const size_t next_right_offset = next_sub_path.first.i_id + 1 * vertex_size_floats;
                // update next segment
                update_position_at(next_vbuffer, next_right_offset, shared_vertex);
            }
        };
        //BBS: modify a lot of this function to support arc move
        auto match_left_vertices_with_internal_point = [&](const Path::Sub_Path& prev_sub_path, const Path::Sub_Path& next_sub_path,
            size_t curr_s_id, bool is_internal_point, size_t interpolation_point_id, size_t vertex_size_floats, const Vec3f& displacement_vec) {
            if (&prev_sub_path == &next_sub_path || is_internal_point) { // previous and next segment are both contained into to the same vertex buffer
                VertexBuffer& vbuffer = v_multibuffer[prev_sub_path.first.b_id];
                // offset into the vertex buffer of the next segment 1st vertex
                size_t temp_offset = prev_sub_path.last.s_id - curr_s_id;
                for (size_t i = prev_sub_path.last.s_id; i > curr_s_id; i--) {
                    size_t move_id = m_ssid_to_moveid_map[i];
                    temp_offset += (gcode_result.moves[move_id].is_arc_move() ? gcode_result.moves[move_id].interpolation_points.size() : 0);
                }
                if (is_internal_point) {
                    size_t move_id = m_ssid_to_moveid_map[curr_s_id];
                    temp_offset += (gcode_result.moves[move_id].interpolation_points.size() - interpolation_point_id);
                }
                const size_t next_1st_offset = temp_offset * 6 * vertex_size_floats;
                // offset into the vertex buffer of the left vertex of the previous segment
                const size_t prev_left_offset = prev_sub_path.last.i_id - next_1st_offset - 1 * vertex_size_floats;
                // new position of the left vertices
                const Vec3f shared_vertex = extract_position_at(vbuffer, prev_left_offset) + displacement_vec;
                // update previous segment
                update_position_at(vbuffer, prev_left_offset, shared_vertex);
                // offset into the vertex buffer of the left vertex of the next segment
                const size_t next_left_offset = prev_sub_path.last.i_id - next_1st_offset + 1 * vertex_size_floats;
                // update next segment
                update_position_at(vbuffer, next_left_offset, shared_vertex);
            }
            else { // previous and next segment are contained into different vertex buffers
                VertexBuffer& prev_vbuffer = v_multibuffer[prev_sub_path.first.b_id];
                VertexBuffer& next_vbuffer = v_multibuffer[next_sub_path.first.b_id];
                // offset into the previous vertex buffer of the left vertex of the previous segment
                const size_t prev_left_offset = prev_sub_path.last.i_id - 1 * vertex_size_floats;
                // new position of the left vertices
                const Vec3f shared_vertex = extract_position_at(prev_vbuffer, prev_left_offset) + displacement_vec;
                // update previous segment
                update_position_at(prev_vbuffer, prev_left_offset, shared_vertex);
                // offset into the next vertex buffer of the left vertex of the next segment
                const size_t next_left_offset = next_sub_path.first.i_id + 3 * vertex_size_floats;
                // update next segment
                update_position_at(next_vbuffer, next_left_offset, shared_vertex);
            }
        };

        size_t vertex_size_floats = t_buffer.vertices.vertex_size_floats();
        for (const Path& path : t_buffer.paths) {
            //BBS: the two segments of the path sharing the current vertex may belong
            //to two different vertex buffers
            size_t prev_sub_path_id = 0;
            size_t next_sub_path_id = 0;
            const size_t path_vertices_count = path.vertices_count();
            const float half_width = 0.5f * path.width;
            // BBS: modify a lot to support arc move which has internal points
            for (size_t j = 1; j < path_vertices_count; ++j) {
                size_t curr_s_id = path.sub_paths.front().first.s_id + j;
                size_t move_id = m_ssid_to_moveid_map[curr_s_id];
                int interpolation_points_num = gcode_result.moves[move_id].is_arc_move_with_interpolation_points()?
                                                    gcode_result.moves[move_id].interpolation_points.size() : 0;
                int loop_num = interpolation_points_num;
                //BBS: select the subpaths which contains the previous/next segments
                if (!path.sub_paths[prev_sub_path_id].contains(curr_s_id))
                    ++prev_sub_path_id;
                if (j == path_vertices_count - 1) {
                    if (!gcode_result.moves[move_id].is_arc_move_with_interpolation_points())
                        break;   // BBS: the last move has no internal point.
                    loop_num--;  //BBS: don't need to handle the endpoint of the last arc move of path
                    next_sub_path_id = prev_sub_path_id;
                } else {
                    if (!path.sub_paths[next_sub_path_id].contains(curr_s_id + 1))
                        ++next_sub_path_id;
                }
                const Path::Sub_Path& prev_sub_path = path.sub_paths[prev_sub_path_id];
                const Path::Sub_Path& next_sub_path = path.sub_paths[next_sub_path_id];

                // BBS: smooth triangle toolpaths corners including arc move which has internal interpolation point
                for (int k = 0; k <= loop_num; k++) {
                    const Vec3f& prev = k==0?
                                        gcode_result.moves[move_id - 1].position :
                                        gcode_result.moves[move_id].interpolation_points[k-1];
                    const Vec3f& curr = k==interpolation_points_num?
                                        gcode_result.moves[move_id].position :
                                        gcode_result.moves[move_id].interpolation_points[k];
                    const Vec3f& next = k < interpolation_points_num - 1?
                                        gcode_result.moves[move_id].interpolation_points[k+1]:
                                        (k == interpolation_points_num - 1? gcode_result.moves[move_id].position :
                                        (gcode_result.moves[move_id + 1].is_arc_move_with_interpolation_points()?
                                        gcode_result.moves[move_id + 1].interpolation_points[0] :
                                        gcode_result.moves[move_id + 1].position));

                    const Vec3f prev_dir = (curr - prev).normalized();
                    const Vec3f prev_right = Vec3f(prev_dir.y(), -prev_dir.x(), 0.0f).normalized();
                    const Vec3f prev_up = prev_right.cross(prev_dir);

                    const Vec3f next_dir = (next - curr).normalized();

                    const bool is_right_turn = prev_up.dot(prev_dir.cross(next_dir)) <= 0.0f;
                    const float cos_dir = prev_dir.dot(next_dir);
                    // whether the angle between adjacent segments is greater than 45 degrees
                    const bool is_sharp = cos_dir < 0.7071068f;

                    float displacement = 0.0f;
                    if (cos_dir > -0.9998477f) {
                        // if the angle between adjacent segments is smaller than 179 degrees
                        Vec3f med_dir = (prev_dir + next_dir).normalized();
                        displacement = half_width * ::tan(::acos(std::clamp(next_dir.dot(med_dir), -1.0f, 1.0f)));
                    }

                    const float sq_prev_length = (curr - prev).squaredNorm();
                    const float sq_next_length = (next - curr).squaredNorm();
                    const float sq_displacement = sqr(displacement);
                    const bool can_displace = displacement > 0.0f && sq_displacement < sq_prev_length&& sq_displacement < sq_next_length;
                    bool is_internal_point = interpolation_points_num > k;

                    if (can_displace) {
                        // displacement to apply to the vertices to match
                        Vec3f displacement_vec = displacement * prev_dir;
                        // matches inner corner vertices
                        if (is_right_turn)
                            match_right_vertices_with_internal_point(prev_sub_path, next_sub_path, curr_s_id, is_internal_point, k, vertex_size_floats, -displacement_vec);
                        else
                            match_left_vertices_with_internal_point(prev_sub_path, next_sub_path, curr_s_id, is_internal_point, k, vertex_size_floats, -displacement_vec);

                        if (!is_sharp) {
                            //BBS: matches outer corner vertices
                            if (is_right_turn)
                                match_left_vertices_with_internal_point(prev_sub_path, next_sub_path, curr_s_id, is_internal_point, k, vertex_size_floats, displacement_vec);
                            else
                                match_right_vertices_with_internal_point(prev_sub_path, next_sub_path, curr_s_id, is_internal_point, k, vertex_size_floats, displacement_vec);
                        }
                    }
                }
            }
        }
    };

#if ENABLE_GCODE_VIEWER_STATISTICS
    auto load_vertices_time = std::chrono::high_resolution_clock::now();
    m_statistics.load_vertices = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::high_resolution_clock::now() - start_time).count();
#endif // ENABLE_GCODE_VIEWER_STATISTICS

    // smooth toolpaths corners for TBuffers using triangles
    for (size_t i = 0; i < m_buffers.size(); ++i) {
        const TBuffer& t_buffer = m_buffers[i];
        if (t_buffer.render_primitive_type == TBuffer::ERenderPrimitiveType::Triangle) {
            smooth_triangle_toolpaths_corners(t_buffer, vertices[i]);
        }
    }

    // dismiss, no more needed
    std::vector<size_t>().swap(biased_seams_ids);

    for (MultiVertexBuffer& v_multibuffer : vertices) {
        for (VertexBuffer& v_buffer : v_multibuffer) {
            v_buffer.shrink_to_fit();
        }
    }

    // move the wipe toolpaths half height up to render them on proper position
    MultiVertexBuffer& wipe_vertices = vertices[buffer_id(EMoveType::Wipe)];
    for (VertexBuffer& v_buffer : wipe_vertices) {
        for (size_t i = 2; i < v_buffer.size(); i += 3) {
            v_buffer[i] += 0.5f * GCodeProcessor::Wipe_Height;
        }
    }

    // send vertices data to gpu, where needed
    for (size_t i = 0; i < m_buffers.size(); ++i) {
        TBuffer& t_buffer = m_buffers[i];
        if (t_buffer.render_primitive_type == TBuffer::ERenderPrimitiveType::InstancedModel) {
            const InstanceBuffer& inst_buffer = instances[i];
            if (!inst_buffer.empty()) {
                t_buffer.model.instances.buffer = inst_buffer;
                t_buffer.model.instances.s_ids = instances_ids[i];
                t_buffer.model.instances.offsets = instances_offsets[i];
            }
        }
        else {
            if (t_buffer.render_primitive_type == TBuffer::ERenderPrimitiveType::BatchedModel) {
                const InstanceBuffer& inst_buffer = instances[i];
                if (!inst_buffer.empty()) {
                    t_buffer.model.instances.buffer = inst_buffer;
                    t_buffer.model.instances.s_ids = instances_ids[i];
                    t_buffer.model.instances.offsets = instances_offsets[i];
                }
            }
            const MultiVertexBuffer& v_multibuffer = vertices[i];
            for (const VertexBuffer& v_buffer : v_multibuffer) {
                const size_t size_elements = v_buffer.size();
                const size_t size_bytes = size_elements * sizeof(float);
                const size_t vertices_count = size_elements / t_buffer.vertices.vertex_size_floats();
                t_buffer.vertices.count += vertices_count;

#if ENABLE_GCODE_VIEWER_STATISTICS
                m_statistics.total_vertices_gpu_size += static_cast<int64_t>(size_bytes);
                m_statistics.max_vbuffer_gpu_size = std::max(m_statistics.max_vbuffer_gpu_size, static_cast<int64_t>(size_bytes));
                ++m_statistics.vbuffers_count;
#endif // ENABLE_GCODE_VIEWER_STATISTICS

                GLuint id = 0;
                glsafe(::glGenBuffers(1, &id));
                glsafe(::glBindBuffer(GL_ARRAY_BUFFER, id));
                glsafe(::glBufferData(GL_ARRAY_BUFFER, size_bytes, v_buffer.data(), GL_STATIC_DRAW));
                glsafe(::glBindBuffer(GL_ARRAY_BUFFER, 0));

                t_buffer.vertices.vbos.push_back(static_cast<unsigned int>(id));
                t_buffer.vertices.sizes.push_back(size_bytes);
            }
        }
    }

#if ENABLE_GCODE_VIEWER_STATISTICS
    auto smooth_vertices_time = std::chrono::high_resolution_clock::now();
    m_statistics.smooth_vertices = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::high_resolution_clock::now() - load_vertices_time).count();
#endif // ENABLE_GCODE_VIEWER_STATISTICS
   log_memory_usage("Loaded G-code generated vertex buffers ", vertices, indices);

   // dismiss vertices data, no more needed
    std::vector<MultiVertexBuffer>().swap(vertices);
    std::vector<InstanceBuffer>().swap(instances);
    std::vector<InstanceIdBuffer>().swap(instances_ids);

    // toolpaths data -> extract indices from result
    // paths may have been filled while extracting vertices,
    // so reset them, they will be filled again while extracting indices
    for (TBuffer& buffer : m_buffers) {
        buffer.paths.clear();
    }

    // variable used to keep track of the current vertex buffers index and size
    using CurrVertexBuffer = std::pair<unsigned int, size_t>;
    std::vector<CurrVertexBuffer> curr_vertex_buffers(m_buffers.size(), { 0, 0 });

    // variable used to keep track of the vertex buffers ids
    using VboIndexList = std::vector<unsigned int>;
    std::vector<VboIndexList> vbo_indices(m_buffers.size());

    seams_count = 0;

    for (size_t i = 0; i < m_moves_count; ++i) {
        const GCodeProcessorResult::MoveVertex& curr = gcode_result.moves[i];
        if (curr.type == EMoveType::Seam)
            ++seams_count;

        size_t move_id = i - seams_count;

        // skip first vertex
        if (i == 0)
            continue;

        const GCodeProcessorResult::MoveVertex& prev = gcode_result.moves[i - 1];
        const GCodeProcessorResult::MoveVertex* next = nullptr;
        if (i < m_moves_count - 1)
            next = &gcode_result.moves[i + 1];

        ++progress_count;
        // NEOTKO: mismo peligro que arriba (#753). Upstream solo parcheo el primer bucle.
        if (progress_dialog != nullptr && progress_count % progress_threshold == 0 && wxGetApp().mainframe != nullptr) {
            progress_dialog->Update(int(100.0f * float(m_moves_count + i) / (2.0f * float(m_moves_count))),
                _L("Generating geometry index data") + ": " + wxNumberFormatter::ToString(100.0 * double(i) / double(m_moves_count), 0, wxNumberFormatter::Style_None) + "%");
            progress_dialog->Fit();
            progress_count = 0;
        }

        const unsigned char id = buffer_id(curr.type);
        TBuffer& t_buffer = m_buffers[id];
        MultiIndexBuffer& i_multibuffer = indices[id];
        CurrVertexBuffer& curr_vertex_buffer = curr_vertex_buffers[id];
        VboIndexList& vbo_index_list = vbo_indices[id];

        // ensure there is at least one index buffer
        if (i_multibuffer.empty()) {
            i_multibuffer.push_back(IndexBuffer());
            if (!t_buffer.vertices.vbos.empty())
                vbo_index_list.push_back(t_buffer.vertices.vbos[curr_vertex_buffer.first]);
        }

        // if adding the indices for the current segment exceeds the threshold size of the current index buffer
        // create another index buffer
        // BBS: get the point number and then judge whether the remaining buffer is enough
        size_t points_num = curr.is_arc_move_with_interpolation_points() ? curr.interpolation_points.size() + 1 : 1;
        size_t indiced_size_to_add = (t_buffer.render_primitive_type == TBuffer::ERenderPrimitiveType::BatchedModel) ? t_buffer.model.data.indices_size_bytes() : points_num * t_buffer.max_indices_per_segment_size_bytes();
        if (i_multibuffer.back().size() * sizeof(IBufferType) >= IBUFFER_THRESHOLD_BYTES - indiced_size_to_add) {
            i_multibuffer.push_back(IndexBuffer());
            vbo_index_list.push_back(t_buffer.vertices.vbos[curr_vertex_buffer.first]);
            if (t_buffer.render_primitive_type != TBuffer::ERenderPrimitiveType::BatchedModel) {
                Path& last_path = t_buffer.paths.back();
                last_path.add_sub_path(prev, static_cast<unsigned int>(i_multibuffer.size()) - 1, 0, move_id - 1);
            }
        }

        // if adding the vertices for the current segment exceeds the threshold size of the current vertex buffer
        // create another index buffer
        // BBS: support multi points in one MoveVertice, should multiply point number
        size_t vertices_size_to_add = (t_buffer.render_primitive_type == TBuffer::ERenderPrimitiveType::BatchedModel) ? t_buffer.model.data.vertices_size_bytes() : points_num * t_buffer.max_vertices_per_segment_size_bytes();
        if (curr_vertex_buffer.second * t_buffer.vertices.vertex_size_bytes() > t_buffer.vertices.max_size_bytes() - vertices_size_to_add) {
            i_multibuffer.push_back(IndexBuffer());

            ++curr_vertex_buffer.first;
            curr_vertex_buffer.second = 0;
            vbo_index_list.push_back(t_buffer.vertices.vbos[curr_vertex_buffer.first]);

            if (t_buffer.render_primitive_type != TBuffer::ERenderPrimitiveType::BatchedModel) {
                Path& last_path = t_buffer.paths.back();
                last_path.add_sub_path(prev, static_cast<unsigned int>(i_multibuffer.size()) - 1, 0, move_id - 1);
            }
        }

        IndexBuffer& i_buffer = i_multibuffer.back();

        switch (t_buffer.render_primitive_type)
        {
        case TBuffer::ERenderPrimitiveType::Line: {
            add_indices_as_line(prev, curr, t_buffer, curr_vertex_buffer.second, static_cast<unsigned int>(i_multibuffer.size()) - 1, i_buffer, move_id);
            break;
        }
        case TBuffer::ERenderPrimitiveType::Triangle: {
            add_indices_as_solid(prev, curr, next, t_buffer, curr_vertex_buffer.second, static_cast<unsigned int>(i_multibuffer.size()) - 1, i_buffer, move_id);
            break;
        }
        case TBuffer::ERenderPrimitiveType::BatchedModel: {
            add_indices_as_model_batch(t_buffer.model.data, i_buffer, curr_vertex_buffer.second);
            curr_vertex_buffer.second += t_buffer.model.data.vertices_count();
            break;
        }
        default: { break; }
        }
    }

    for (MultiIndexBuffer& i_multibuffer : indices) {
        for (IndexBuffer& i_buffer : i_multibuffer) {
            i_buffer.shrink_to_fit();
        }
    }

    // toolpaths data -> send indices data to gpu
    for (size_t i = 0; i < m_buffers.size(); ++i) {
        TBuffer& t_buffer = m_buffers[i];
        if (t_buffer.render_primitive_type != TBuffer::ERenderPrimitiveType::InstancedModel) {
            const MultiIndexBuffer& i_multibuffer = indices[i];
            for (const IndexBuffer& i_buffer : i_multibuffer) {
                const size_t size_elements = i_buffer.size();
                const size_t size_bytes = size_elements * sizeof(IBufferType);

                // stores index buffer informations into TBuffer
                t_buffer.indices.push_back(IBuffer());
                IBuffer& ibuf = t_buffer.indices.back();
                ibuf.count = size_elements;
                ibuf.vbo = vbo_indices[i][t_buffer.indices.size() - 1];

#if ENABLE_GCODE_VIEWER_STATISTICS
                m_statistics.total_indices_gpu_size += static_cast<int64_t>(size_bytes);
                m_statistics.max_ibuffer_gpu_size = std::max(m_statistics.max_ibuffer_gpu_size, static_cast<int64_t>(size_bytes));
                ++m_statistics.ibuffers_count;
#endif // ENABLE_GCODE_VIEWER_STATISTICS

                glsafe(::glGenBuffers(1, &ibuf.ibo));
                glsafe(::glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibuf.ibo));
                glsafe(::glBufferData(GL_ELEMENT_ARRAY_BUFFER, size_bytes, i_buffer.data(), GL_STATIC_DRAW));
                glsafe(::glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0));
            }
        }
    }

    if (progress_dialog != nullptr && wxGetApp().mainframe != nullptr) {   // Upstream Snapmaker #753
        progress_dialog->Update(100, "");
        progress_dialog->Fit();
    }

#if ENABLE_GCODE_VIEWER_STATISTICS
    for (const TBuffer& buffer : m_buffers) {
        m_statistics.paths_size += SLIC3R_STDVEC_MEMSIZE(buffer.paths, Path);
    }

    auto update_segments_count = [&](EMoveType type, int64_t& count) {
        unsigned int id = buffer_id(type);
        const MultiIndexBuffer& buffers = indices[id];
        int64_t indices_count = 0;
        for (const IndexBuffer& buffer : buffers) {
            indices_count += buffer.size();
        }
        const TBuffer& t_buffer = m_buffers[id];
        if (t_buffer.render_primitive_type == TBuffer::ERenderPrimitiveType::Triangle)
            indices_count -= static_cast<int64_t>(12 * t_buffer.paths.size()); // remove the starting + ending caps = 4 triangles

        count += indices_count / t_buffer.indices_per_segment();
    };

    update_segments_count(EMoveType::Travel, m_statistics.travel_segments_count);
    update_segments_count(EMoveType::Wipe, m_statistics.wipe_segments_count);
    update_segments_count(EMoveType::Extrude, m_statistics.extrude_segments_count);

    m_statistics.load_indices = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::high_resolution_clock::now() - smooth_vertices_time).count();
#endif // ENABLE_GCODE_VIEWER_STATISTICS

   log_memory_usage("Loaded G-code generated indices buffers ", vertices, indices);

   // dismiss indices data, no more needed
    std::vector<MultiIndexBuffer>().swap(indices);

    // NEOTKO_REALCOLOR_TAG s251 (Fase 0 del brillo anisótropo): volcado de MEDIDA del eje de
    // impresión, canal ORCA_DEBUG_REALCOLOR. Existe porque el plan pedía explícitamente medir antes
    // de decidir, y hay dos cosas que sólo se pueden comprobar con un gcode real delante:
    //
    //  (a) ¿Cuántos segmentos tiene un Path de top? La predicción es POCOS — un Path nuevo arranca
    //      cuando cambia el tipo de movimiento (ver `prev.type != curr.type` en add_vertices_as_solid)
    //      y entre dos scanlines de un top hay un travel, así que cada scanline debería caer en su
    //      propio Path. Si sale así, el eje de un top es prácticamente EXACTO, no un promedio.
    //  (b) ¿Sale la confianza donde debe? Un top solid infill tiene que dar ~1.0 y un perímetro
    //      externo ~0.0. Si el perímetro NO sale bajo, la protección automática no funciona y el
    //      efecto se estaría aplicando donde no hay eje.
    //
    // Se resume POR ROLE, no por path: un gcode real tiene cientos de miles de paths y un log de
    // esa longitud no se lee, se ignora. Todo el bloque va detrás de NeoDebug::enabled() para que
    // en una sesión normal no cueste ni el recorrido.
    if (NeoDebug::enabled(NeoDebug::REALCOLOR)) {
        struct AxisStat { size_t paths = 0; double conf_sum = 0.0; size_t conf_high = 0; size_t verts = 0; };
        std::map<int, AxisStat> by_role;
        const TBuffer& ex_buffer = m_buffers[buffer_id(EMoveType::Extrude)];
        for (const Path& p : ex_buffer.paths) {
            const std::array<float, 3> axis = realcolor_bead_axis(p.bead_axis_acc);
            AxisStat& st = by_role[(int)p.role];
            ++st.paths;
            st.conf_sum += axis[2];
            if (axis[2] >= 0.9f) ++st.conf_high;
            st.verts += p.vertices_count();
        }
        NeoDebug::write(NeoDebug::REALCOLOR, "=== s251 bead-axis measurement (aniso sheen, phase 0) ===");
        NeoDebug::write(NeoDebug::REALCOLOR, "role | paths | avg_verts/path | avg_conf | %conf>=0.90");
        for (const auto& kv : by_role) {
            const AxisStat& st = kv.second;
            if (st.paths == 0) continue;
            std::ostringstream os;
            os << ExtrusionEntity::role_to_string((ExtrusionRole)kv.first)
               << " | " << st.paths
               << " | " << ((double)st.verts / (double)st.paths)
               << " | " << (st.conf_sum / (double)st.paths)
               << " | " << (100.0 * (double)st.conf_high / (double)st.paths) << "%";
            NeoDebug::write(NeoDebug::REALCOLOR, os.str());
        }
        NeoDebug::write(NeoDebug::REALCOLOR,
            "EXPECTED: top/solid infill -> avg_verts/path low (~2 = una scanline por Path) y avg_conf ~1.0; "
            "external perimeter -> avg_conf ~0.0 (bucle cerrado, sin eje dominante). Si el perimetro NO sale "
            "bajo, el apagado automatico por confianza no esta funcionando.");
    }

    // layers zs / roles / extruder ids -> extract from result
    extract_layer_metadata(gcode_result);

    // change color of paths whose layer contains option points
    if (!options_zs.empty()) {
        TBuffer& extrude_buffer = m_buffers[buffer_id(EMoveType::Extrude)];
        for (Path& path : extrude_buffer.paths) {
            const float z = path.sub_paths.front().first.position.z();
            if (std::find_if(options_zs.begin(), options_zs.end(), [z](float f) { return f - EPSILON <= z && z <= f + EPSILON; }) != options_zs.end())
                path.cp_color_id = 255 - path.cp_color_id;
        }
    }

#if ENABLE_GCODE_VIEWER_STATISTICS
    m_statistics.load_time = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::high_resolution_clock::now() - start_time).count();
#endif // ENABLE_GCODE_VIEWER_STATISTICS

    if (progress_dialog != nullptr)
        progress_dialog->Destroy();
}

void GCodeViewer::load_shells(const Print& print, bool initialized, bool force_previewing)
{
    BOOST_LOG_TRIVIAL(info) << __FUNCTION__ << boost::format(": initialized=%1%, force_previewing=%2%")%initialized %force_previewing;
    if ((print.id().id == m_shells.print_id)&&(print.get_modified_count() == m_shells.print_modify_count)) {
        //BBS: update force previewing logic
        if (force_previewing)
            m_shells.previewing = force_previewing;
        //already loaded
        BOOST_LOG_TRIVIAL(info) << __FUNCTION__ << boost::format(": already loaded, print=%1% print_id=%2%, print_modify_count=%3%, force_previewing %4%")%(&print) %m_shells.print_id %m_shells.print_modify_count %force_previewing;
        return;
    }

    //reset shell firstly
    reset_shell();

    //BBS: move behind of reset_shell, to clear previous shell for empty plate
    if (print.objects().empty()) {
        // no shells, return
        return;
    }
    // adds objects' volumes
    // BBS: fix the issue that object_idx is not assigned as index of Model.objects array
    int object_count = 0;
    const ModelObjectPtrs& model_objs = wxGetApp().model().objects;
    for (const PrintObject* obj : print.objects()) {
        const ModelObject* model_obj = obj->model_object();

        int object_idx = -1;
        for (int idx = 0; idx < model_objs.size(); idx++) {
            if (model_objs[idx]->id() == model_obj->id()) {
                object_idx = idx;
                break;
            }
        }

        // BBS: object may be deleted when this method is called when deleting an object
        if (object_idx == -1)
            continue;

        std::vector<int> instance_ids(model_obj->instances.size());
        //BBS: only add the printable instance
        int instance_index = 0;
        for (int i = 0; i < (int)model_obj->instances.size(); ++i) {
            //BBS: only add the printable instance
            if (model_obj->instances[i]->is_printable())
                instance_ids[instance_index++] = i;
        }
        instance_ids.resize(instance_index);

        size_t current_volumes_count = m_shells.volumes.volumes.size();
        m_shells.volumes.load_object(model_obj, object_idx, instance_ids, "object", initialized, false);

        // adjust shells' z if raft is present
        const SlicingParameters& slicing_parameters = obj->slicing_parameters();
        if (slicing_parameters.object_print_z_min != 0.0) {
            const Vec3d z_offset = slicing_parameters.object_print_z_min * Vec3d::UnitZ();
            for (size_t i = current_volumes_count; i < m_shells.volumes.volumes.size(); ++i) {
                GLVolume* v = m_shells.volumes.volumes[i];
                v->set_volume_offset(v->get_volume_offset() + z_offset);
            }
        }

        object_count++;
    }

    // Orca: disable wipe tower shell
    // if (wxGetApp().preset_bundle->printers.get_edited_preset().printer_technology() == ptFFF) {
        //     // BBS: adds wipe tower's volume
        //     std::vector<unsigned int> print_extruders = print.extruders(true);
        //     int extruders_count = print_extruders.size();

        //     const double max_z = print.objects()[0]->model_object()->get_model()->bounding_box().max(2);
        //     const PrintConfig& config = print.config();
        //     if (config.enable_prime_tower &&
            //         (print.enable_timelapse_print() || (extruders_count > 1 && (config.print_sequence == PrintSequence::ByLayer)))) {
            //         const float depth = print.wipe_tower_data(extruders_count).depth;
            //         const float brim_width = print.wipe_tower_data(extruders_count).brim_width;

            //         int plate_idx = print.get_plate_index();
            //         Vec3d plate_origin = print.get_plate_origin();
            //         double wipe_tower_x = config.wipe_tower_x.get_at(plate_idx) + plate_origin(0);
            //         double wipe_tower_y = config.wipe_tower_y.get_at(plate_idx) + plate_origin(1);
            //         m_shells.volumes.load_wipe_tower_preview(1000, wipe_tower_x, wipe_tower_y, config.prime_tower_width, depth, max_z, config.wipe_tower_rotation_angle,
                //             !print.is_step_done(psWipeTower), brim_width, initialized);
        //     }
    // }

    // remove modifiers
    while (true) {
        GLVolumePtrs::iterator it = std::find_if(m_shells.volumes.volumes.begin(), m_shells.volumes.volumes.end(), [](GLVolume* volume) { return volume->is_modifier; });
        if (it != m_shells.volumes.volumes.end()) {
            delete (*it);
            m_shells.volumes.volumes.erase(it);
        }
        else
            break;
    }

    for (GLVolume* volume : m_shells.volumes.volumes) {
        volume->zoom_to_volumes = false;
        volume->color.a(0.5f);
        volume->force_native_color = true;
        volume->set_render_color();
        //BBS: add shell bounding box logic
        m_shell_bounding_box.merge(volume->transformed_bounding_box());
    }

    //BBS: always load shell when preview
    m_shells.print_id = print.id().id;
    m_shells.print_modify_count = print.get_modified_count();
    m_shells.previewing = true;
    BOOST_LOG_TRIVIAL(debug) << __FUNCTION__ << boost::format(": shell loaded, id change to %1%, modify_count %2%, object count %3%, glvolume count %4%")
        % m_shells.print_id % m_shells.print_modify_count % object_count %m_shells.volumes.volumes.size();
}

void GCodeViewer::refresh_render_paths(bool keep_sequential_current_first, bool keep_sequential_current_last) const
{
#if ENABLE_GCODE_VIEWER_STATISTICS
    auto start_time = std::chrono::high_resolution_clock::now();
#endif // ENABLE_GCODE_VIEWER_STATISTICS

    BOOST_LOG_TRIVIAL(debug) << __FUNCTION__ << boost::format(": enter, m_buffers size %1%!")%m_buffers.size();
    auto extrusion_color = [this](const Path& path) {
        ColorRGBA color;
        switch (m_view_type)
        {
        case EViewType::FeatureType:    { color = Extrusion_Role_Colors[static_cast<unsigned int>(path.role)]; break; }
        case EViewType::Height:         { color = m_extrusions.ranges.height.get_color_at(path.height); break; }
        case EViewType::Width:          { color = m_extrusions.ranges.width.get_color_at(path.width); break; }
        case EViewType::Feedrate:       { color = m_extrusions.ranges.feedrate.get_color_at(path.feedrate); break; }
        case EViewType::FanSpeed:       { color = m_extrusions.ranges.fan_speed.get_color_at(path.fan_speed); break; }
        case EViewType::Temperature:    { color = m_extrusions.ranges.temperature.get_color_at(path.temperature); break; }
        case EViewType::LayerTime:      { color = m_extrusions.ranges.layer_duration.get_color_at(path.layer_time); break; }
        case EViewType::LayerTimeLog:   { color = m_extrusions.ranges.layer_duration_log.get_color_at(path.layer_time); break; }
        case EViewType::VolumetricRate: { color = m_extrusions.ranges.volumetric_rate.get_color_at(path.volumetric_rate); break; }
        case EViewType::Tool:
        case EViewType::RealColor:      // NEOTKO_REALCOLOR_TAG: M1 flat fallback, real compositing lives in render_toolpaths_realcolor()
        case EViewType::GCodeReprocessor: { color = m_tools.m_tool_colors[path.extruder_id]; break; } // NEOTKO_GCODE_REPROCESSOR (s216): color by tool while editing by-tool rules, same as Tool/RealColor
        case EViewType::ColorPrint:     {
            if (path.cp_color_id >= static_cast<unsigned char>(m_tools.m_tool_colors.size()))
                color = ColorRGBA::GRAY();
            else {
                color = m_tools.m_tool_colors[path.cp_color_id];
                color = adjust_color_for_rendering(color);
            }
            break;
        }
        case EViewType::FilamentId: {
            float id = float(path.extruder_id)/256;
            float role = float(path.role) / 256;
            color      = {id, role, id, 1.0f};
            break;
        }
        default: { color = ColorRGBA::WHITE(); break; }
        }

        return color;
    };

    auto travel_color = [](const Path& path) {
        return (path.delta_extruder < 0.0f) ? Travel_Colors[2] /* Retract */ :
            ((path.delta_extruder > 0.0f) ? Travel_Colors[1] /* Extrude */ :
                Travel_Colors[0] /* Move */);
    };

    auto is_in_layers_range = [this](const Path& path, size_t min_id, size_t max_id) {
        auto in_layers_range = [this, min_id, max_id](size_t id) {
            return m_layers.get_endpoints_at(min_id).first <= id && id <= m_layers.get_endpoints_at(max_id).last;
        };

        return in_layers_range(path.sub_paths.front().first.s_id) && in_layers_range(path.sub_paths.back().last.s_id);
    };

    //BBS
    auto is_extruder_in_layer_range = [this](const Path& path, size_t extruder_id) {
        return path.extruder_id == extruder_id;
    };


    auto is_travel_in_layers_range = [this](size_t path_id, size_t min_id, size_t max_id) {
        const TBuffer& buffer = m_buffers[buffer_id(EMoveType::Travel)];
        if (path_id >= buffer.paths.size())
            return false;

        Path path = buffer.paths[path_id];
        size_t first = path_id;
        size_t last = path_id;

        // check adjacent paths
        while (first > 0 && path.sub_paths.front().first.position.isApprox(buffer.paths[first - 1].sub_paths.back().last.position)) {
            --first;
            path.sub_paths.front().first = buffer.paths[first].sub_paths.front().first;
        }
        while (last < buffer.paths.size() - 1 && path.sub_paths.back().last.position.isApprox(buffer.paths[last + 1].sub_paths.front().first.position)) {
            ++last;
            path.sub_paths.back().last = buffer.paths[last].sub_paths.back().last;
        }

        const size_t min_s_id = m_layers.get_endpoints_at(min_id).first;
        const size_t max_s_id = m_layers.get_endpoints_at(max_id).last;

        // Upstream Snapmaker #765 (fdbd87498a): el bucle de arriba FUSIONA caminos adyacentes que
        // se tocan, asi que front()/back() son los extremos de una CADENA que puede cruzar varias
        // capas. Con "||" bastaba con que UN extremo cayera dentro para dibujar la cadena entera, y
        // por eso al mover el slider aparecian lineas de capas que no estaban seleccionadas.
        //
        // s302, medido: el isApprox de arriba compara un Vec3f ENTERO, o sea tambien la Z, con
        // precision relativa de ~1e-5 sobre la norma (milesimas de mm a escala de plato). Una altura
        // de capa esta tres ordenes por encima, asi que una cadena NO puede fusionarse a traves de un
        // cambio de capa: cada cadena vive dentro de su capa y el && da lo mismo que el ||.
        // La unica excepcion es la Z CONTINUA, es decir modo espiral, donde la pieza entera es una
        // sola cadena y con && podria no dibujarse salvo con el rango completo. Si alguna vez importa,
        // la vuelta atras es cambiar este && por || y nada mas.
        return (min_s_id <= path.sub_paths.front().first.s_id && path.sub_paths.front().first.s_id <= max_s_id) &&
            (min_s_id <= path.sub_paths.back().last.s_id && path.sub_paths.back().last.s_id <= max_s_id);
    };

#if ENABLE_GCODE_VIEWER_STATISTICS
    Statistics* statistics = const_cast<Statistics*>(&m_statistics);
    statistics->render_paths_size = 0;
    statistics->models_instances_size = 0;
#endif // ENABLE_GCODE_VIEWER_STATISTICS

    const bool top_layer_only = true;

    //BBS
    SequentialView::Endpoints global_endpoints = { m_sequential_view.gcode_ids.size() , 0 };
    SequentialView::Endpoints top_layer_endpoints = global_endpoints;
    SequentialView* sequential_view = const_cast<SequentialView*>(&m_sequential_view);
    // NEOTKO: antes era `if (top_layer_only || !keep_sequential_current_first)`, y como top_layer_only
    // esta hardcodeado a true (arriba), el limite INFERIOR del rango se machacaba SIEMPRE. Ese era el
    // motivo de que el tirador de inicio no recortara nada. Ahora manda solo quien llama.
    if (!keep_sequential_current_first) sequential_view->current.first = 0;
    //BBS
    if (!keep_sequential_current_last) sequential_view->current.last = m_sequential_view.gcode_ids.size();

    // first pass: collect visible paths and update sequential view data
    std::vector<std::tuple<unsigned char, unsigned int, unsigned int, unsigned int>> paths;

    for (size_t b = 0; b < m_buffers.size(); ++b) {
        TBuffer& buffer = const_cast<TBuffer&>(m_buffers[b]);
        // reset render paths
        buffer.render_paths.clear();

        if (!buffer.visible)
            continue;

        if (buffer.render_primitive_type == TBuffer::ERenderPrimitiveType::InstancedModel ||
            buffer.render_primitive_type == TBuffer::ERenderPrimitiveType::BatchedModel) {
            for (size_t id : buffer.model.instances.s_ids) {
                if (id < m_layers.get_endpoints_at(m_layers_z_range[0]).first || m_layers.get_endpoints_at(m_layers_z_range[1]).last < id)
                    continue;

                global_endpoints.first = std::min(global_endpoints.first, id);
                global_endpoints.last = std::max(global_endpoints.last, id);

                if (top_layer_only) {
                    if (id < m_layers.get_endpoints_at(m_layers_z_range[1]).first || m_layers.get_endpoints_at(m_layers_z_range[1]).last < id)
                        continue;

                    top_layer_endpoints.first = std::min(top_layer_endpoints.first, id);
                    top_layer_endpoints.last = std::max(top_layer_endpoints.last, id);
                }
            }
        }
        else {
            for (size_t i = 0; i < buffer.paths.size(); ++i) {
                const Path& path = buffer.paths[i];
                if (path.type == EMoveType::Travel) {
                    if (!is_travel_in_layers_range(i, m_layers_z_range[0], m_layers_z_range[1]))
                        continue;
                }
                else if (!is_in_layers_range(path, m_layers_z_range[0], m_layers_z_range[1]))
                    continue;

                if (path.type == EMoveType::Extrude && !is_visible(path))
                    continue;

                if (m_view_type == EViewType::ColorPrint && !m_tools.m_tool_visibles[path.extruder_id])
                    continue;

                // store valid path
                for (size_t j = 0; j < path.sub_paths.size(); ++j) {
                    paths.push_back({ static_cast<unsigned char>(b), path.sub_paths[j].first.b_id, static_cast<unsigned int>(i), static_cast<unsigned int>(j) });
                }

                global_endpoints.first = std::min(global_endpoints.first, path.sub_paths.front().first.s_id);
                global_endpoints.last = std::max(global_endpoints.last, path.sub_paths.back().last.s_id);

                if (top_layer_only) {
                    if (path.type == EMoveType::Travel) {
                        if (is_travel_in_layers_range(i, m_layers_z_range[1], m_layers_z_range[1])) {
                            top_layer_endpoints.first = std::min(top_layer_endpoints.first, path.sub_paths.front().first.s_id);
                            top_layer_endpoints.last = std::max(top_layer_endpoints.last, path.sub_paths.back().last.s_id);
                        }
                    }
                    else if (is_in_layers_range(path, m_layers_z_range[1], m_layers_z_range[1])) {
                        top_layer_endpoints.first = std::min(top_layer_endpoints.first, path.sub_paths.front().first.s_id);
                        top_layer_endpoints.last = std::max(top_layer_endpoints.last, path.sub_paths.back().last.s_id);
                    }
                }
            }
        }
    }

    // update current sequential position
    // NEOTKO: el limite inferior SOLO recorta si el usuario ha movido el tirador de inicio
    // (first_limited). Por defecto se deja en global_endpoints.first, que es lo que permite que el
    // segundo pase siga recogiendo las capas de debajo y las pinte en gris (modo capas apiladas).
    // Cuando SI hay limite se acota contra los endpoints DEFINITIVOS (los de la capa visible con
    // top_layer_only, que es siempre) para que el bloque del toolhead de abajo ya vea el valor final.
    // ⚠️ top_layer_endpoints nace invertido ({size, 0}) y solo lo arregla el primer pase; si no hubo
    // paths en la capa sigue invertido y std::clamp con lo > hi es UB. De ahi la guarda.
    const SequentialView::Endpoints& active_endpoints = top_layer_only ? top_layer_endpoints : global_endpoints;
    const bool active_endpoints_valid = active_endpoints.first <= active_endpoints.last;
    sequential_view->current.first = (keep_sequential_current_first && m_sequential_view.first_limited && active_endpoints_valid) ?
        std::clamp(sequential_view->current.first, active_endpoints.first, active_endpoints.last) :
        global_endpoints.first;
    if (global_endpoints.last == 0) {
m_no_render_path = true;
        sequential_view->current.last = global_endpoints.last;
    } else {
m_no_render_path = false;
        sequential_view->current.last = keep_sequential_current_last ? std::clamp(sequential_view->current.last, global_endpoints.first, global_endpoints.last) : global_endpoints.last;
    }

    // get the world position from the vertex buffer
    // NEOTKO: el toolhead virtual sigue al tirador que se esta manipulando. Con el de inicio activo,
    // lo que interesa ver es DONDE EMPIEZA la ventana, no donde acaba.
    const size_t tracked_s_id = m_sequential_view.track_first ? m_sequential_view.current.first : m_sequential_view.current.last;
    bool found = false;
    for (const TBuffer& buffer : m_buffers) {
        if (buffer.render_primitive_type == TBuffer::ERenderPrimitiveType::InstancedModel ||
            buffer.render_primitive_type == TBuffer::ERenderPrimitiveType::BatchedModel) {
            for (size_t i = 0; i < buffer.model.instances.s_ids.size(); ++i) {
                if (buffer.model.instances.s_ids[i] == tracked_s_id) {
                    size_t offset = i * buffer.model.instances.instance_size_floats();
                    sequential_view->current_position.x() = buffer.model.instances.buffer[offset + 0];
                    sequential_view->current_position.y() = buffer.model.instances.buffer[offset + 1];
                    sequential_view->current_position.z() = buffer.model.instances.buffer[offset + 2];
                    sequential_view->current_offset = buffer.model.instances.offsets[i];
                    found = true;
                    break;
                }
            }
        }
        else {
            // searches the path containing the current position
            for (const Path& path : buffer.paths) {
                if (path.contains(tracked_s_id)) {
                    const int sub_path_id = path.get_id_of_sub_path_containing(tracked_s_id);
                    if (sub_path_id != -1) {
                        const Path::Sub_Path& sub_path = path.sub_paths[sub_path_id];
                        unsigned int offset = static_cast<unsigned int>(tracked_s_id - sub_path.first.s_id);
                        if (offset > 0) {
                            if (buffer.render_primitive_type == TBuffer::ERenderPrimitiveType::Line) {
                                for (size_t i = sub_path.first.s_id + 1; i < tracked_s_id + 1; i++) {
                                    size_t move_id = m_ssid_to_moveid_map[i];
                                    const GCodeProcessorResult::MoveVertex& curr = m_gcode_result->moves[move_id];
                                    if (curr.is_arc_move()) {
                                        offset += curr.interpolation_points.size();
                                    }
                                }
                                offset = 2 * offset - 1;
                            }
                            else if (buffer.render_primitive_type == TBuffer::ERenderPrimitiveType::Triangle) {
                                unsigned int indices_count = buffer.indices_per_segment();
                                // BBS: modify to support moves which has internal point
                                for (size_t i = sub_path.first.s_id + 1; i < tracked_s_id + 1; i++) {
                                    size_t move_id = m_ssid_to_moveid_map[i];
                                    const GCodeProcessorResult::MoveVertex& curr = m_gcode_result->moves[move_id];
                                    if (curr.is_arc_move()) {
                                        offset += curr.interpolation_points.size();
                                    }
                                }
                                offset = indices_count * (offset - 1) + (indices_count - 2);
                                if (sub_path_id == 0)
                                    offset += 6; // add 2 triangles for starting cap
                            }
                        }
                        offset += static_cast<unsigned int>(sub_path.first.i_id);

                        // gets the vertex index from the index buffer on gpu
                        const IBuffer& i_buffer = buffer.indices[sub_path.first.b_id];
                        unsigned int index = 0;
                        glsafe(::glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, i_buffer.ibo));
                        glsafe(::glGetBufferSubData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLintptr>(offset * sizeof(IBufferType)), static_cast<GLsizeiptr>(sizeof(IBufferType)), static_cast<void*>(&index)));
                        glsafe(::glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0));

                        // gets the position from the vertices buffer on gpu
                        glsafe(::glBindBuffer(GL_ARRAY_BUFFER, i_buffer.vbo));
                        glsafe(::glGetBufferSubData(GL_ARRAY_BUFFER, static_cast<GLintptr>(index * buffer.vertices.vertex_size_bytes()), static_cast<GLsizeiptr>(3 * sizeof(float)), static_cast<void*>(sequential_view->current_position.data())));
                        glsafe(::glBindBuffer(GL_ARRAY_BUFFER, 0));

                        sequential_view->current_offset = Vec3f::Zero();
                        found = true;
                        break;
                    }
                }
            }
        }

        if (found)
            break;
    }

    // second pass: filter paths by sequential data and collect them by color
    RenderPath* render_path = nullptr;
    for (const auto& [tbuffer_id, ibuffer_id, path_id, sub_path_id] : paths) {
        TBuffer& buffer = const_cast<TBuffer&>(m_buffers[tbuffer_id]);
        const Path& path = buffer.paths[path_id];
        const Path::Sub_Path& sub_path = path.sub_paths[sub_path_id];
        if (m_sequential_view.current.last < sub_path.first.s_id || sub_path.last.s_id < m_sequential_view.current.first)
            continue;

        ColorRGBA color;
        switch (path.type)
        {
        case EMoveType::Tool_change:
        case EMoveType::Color_change:
        case EMoveType::Pause_Print:
        case EMoveType::Custom_GCode:
        case EMoveType::Retract:
        case EMoveType::Unretract:
        case EMoveType::Seam: { color = option_color(path.type); break; }
        case EMoveType::Extrude: {
            if (!top_layer_only ||
                m_sequential_view.current.last == global_endpoints.last ||
                is_in_layers_range(path, m_layers_z_range[1], m_layers_z_range[1]))
                color = extrusion_color(path);
            else
                color = Neutral_Color;

            break;
        }
        case EMoveType::Travel: {
            if (!top_layer_only || m_sequential_view.current.last == global_endpoints.last || is_travel_in_layers_range(path_id, m_layers_z_range[1], m_layers_z_range[1]))
                color = (m_view_type == EViewType::Feedrate || m_view_type == EViewType::Tool || m_view_type == EViewType::RealColor || m_view_type == EViewType::GCodeReprocessor) ? extrusion_color(path) : travel_color(path);
            else
                color = Neutral_Color;

            break;
        }
        case EMoveType::Wipe: { color = Wipe_Color; break; }
        default: { color = { 0.0f, 0.0f, 0.0f, 1.0f }; break; }
        }

        RenderPath key{ tbuffer_id, color, static_cast<unsigned int>(ibuffer_id), path_id };
        if (render_path == nullptr || !RenderPathPropertyEqual()(*render_path, key)) {
            buffer.render_paths.emplace_back(key);
            render_path = const_cast<RenderPath*>(&buffer.render_paths.back());
        }

        unsigned int delta_1st = 0;
        if (sub_path.first.s_id < m_sequential_view.current.first && m_sequential_view.current.first <= sub_path.last.s_id)
            delta_1st = static_cast<unsigned int>(m_sequential_view.current.first - sub_path.first.s_id);

        unsigned int size_in_indices = 0;
        switch (buffer.render_primitive_type)
        {
        case TBuffer::ERenderPrimitiveType::Line:
        case TBuffer::ERenderPrimitiveType::Triangle: {
            // BBS: modify to support moves which has internal point
            size_t max_s_id = std::min(m_sequential_view.current.last, sub_path.last.s_id);
            size_t min_s_id = std::max(m_sequential_view.current.first, sub_path.first.s_id);
            unsigned int segments_count = max_s_id - min_s_id;
            for (size_t i = min_s_id + 1; i < max_s_id + 1; i++) {
                size_t move_id = m_ssid_to_moveid_map[i];
                const GCodeProcessorResult::MoveVertex& curr = m_gcode_result->moves[move_id];
                if (curr.is_arc_move()) {
                    segments_count += curr.interpolation_points.size();
                }
            }
            size_in_indices = buffer.indices_per_segment() * segments_count;
            break;
        }
        default: { break; }
        }

        if (size_in_indices == 0)
            continue;

        if (buffer.render_primitive_type == TBuffer::ERenderPrimitiveType::Triangle) {
            if (sub_path_id == 0 && delta_1st == 0)
                size_in_indices += 6; // add 2 triangles for starting cap
            if (sub_path_id == path.sub_paths.size() - 1 && path.sub_paths.back().last.s_id <= m_sequential_view.current.last)
                size_in_indices += 6; // add 2 triangles for ending cap
            if (delta_1st > 0)
                size_in_indices -= 6; // remove 2 triangles for corner cap
        }

        render_path->sizes.push_back(size_in_indices);

        if (buffer.render_primitive_type == TBuffer::ERenderPrimitiveType::Triangle) {
            delta_1st *= buffer.indices_per_segment();
            if (delta_1st > 0) {
                delta_1st += 6; // skip 2 triangles for corner cap
                if (sub_path_id == 0)
                    delta_1st += 6; // skip 2 triangles for starting cap
            }
        }

        render_path->offsets.push_back(static_cast<size_t>((sub_path.first.i_id + delta_1st) * sizeof(IBufferType)));
        // NEOTKO_REALCOLOR_TAG: real originating Path for THIS sub-draw, parallel to sizes/
        // offsets — see RenderPath::path_ids in GCodeViewer.hpp for why (color-batching can
        // merge sub-draws from different Paths with different heights, e.g. a PathBlend ramp).
        render_path->path_ids.push_back(path_id);

#if 0
        // check sizes and offsets against index buffer size on gpu
        GLint buffer_size;
        glsafe(::glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, buffer->indices[render_path->ibuffer_id].ibo));
        glsafe(::glGetBufferParameteriv(GL_ELEMENT_ARRAY_BUFFER, GL_BUFFER_SIZE, &buffer_size));
        glsafe(::glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0));
        if (render_path->offsets.back() + render_path->sizes.back() * sizeof(IBufferType) > buffer_size)
            BOOST_LOG_TRIVIAL(error) << "GCodeViewer::refresh_render_paths: Invalid render path data";
#endif
    }

    // Removes empty render paths and sort.
    for (size_t b = 0; b < m_buffers.size(); ++b) {
        TBuffer* buffer = const_cast<TBuffer*>(&m_buffers[b]);
        buffer->render_paths.erase(std::remove_if(buffer->render_paths.begin(), buffer->render_paths.end(),
            [](const auto &path){ return path.sizes.empty() || path.offsets.empty(); }),
            buffer->render_paths.end());
    }

    // second pass: for buffers using instanced and batched models, update the instances render ranges
    for (size_t b = 0; b < m_buffers.size(); ++b) {
        TBuffer& buffer = const_cast<TBuffer&>(m_buffers[b]);
        if (buffer.render_primitive_type != TBuffer::ERenderPrimitiveType::InstancedModel &&
            buffer.render_primitive_type != TBuffer::ERenderPrimitiveType::BatchedModel)
            continue;

        buffer.model.instances.render_ranges.reset();

        if (!buffer.visible || buffer.model.instances.s_ids.empty())
            continue;

        buffer.model.instances.render_ranges.ranges.push_back({ 0, 0, 0, buffer.model.color });
        bool has_second_range = top_layer_only && m_sequential_view.current.last != m_sequential_view.global.last;
        if (has_second_range)
            buffer.model.instances.render_ranges.ranges.push_back({ 0, 0, 0, Neutral_Color });

        if (m_sequential_view.current.first <= buffer.model.instances.s_ids.back() && buffer.model.instances.s_ids.front() <= m_sequential_view.current.last) {
            for (size_t id : buffer.model.instances.s_ids) {
                if (has_second_range) {
                    if (id < m_sequential_view.endpoints.first) {
                        ++buffer.model.instances.render_ranges.ranges.front().offset;
                        if (id <= m_sequential_view.current.first)
                            ++buffer.model.instances.render_ranges.ranges.back().offset;
                        else
                            ++buffer.model.instances.render_ranges.ranges.back().count;
                    }
                    else if (id <= m_sequential_view.current.last)
                        ++buffer.model.instances.render_ranges.ranges.front().count;
                    else
                        break;
                }
                else {
                    if (id <= m_sequential_view.current.first)
                        ++buffer.model.instances.render_ranges.ranges.front().offset;
                    else if (id <= m_sequential_view.current.last)
                        ++buffer.model.instances.render_ranges.ranges.front().count;
                    else
                        break;
                }
            }
        }
    }

    // set sequential data to their final value
    sequential_view->endpoints = top_layer_only ? top_layer_endpoints : global_endpoints;
    // NEOTKO: mismo criterio que arriba — solo se respeta el limite inferior si el usuario lo ha movido.
    // Sin limite se vuelve a endpoints.first, que es el comportamiento original (y deja el tirador de
    // inicio del slider en su minimo, porque update_moves_slider() calcula el span restando esto).
    sequential_view->current.first = (keep_sequential_current_first && m_sequential_view.first_limited &&
                                      sequential_view->endpoints.first <= sequential_view->endpoints.last) ?
        std::clamp(sequential_view->current.first, sequential_view->endpoints.first, sequential_view->endpoints.last) :
        sequential_view->endpoints.first;
    sequential_view->global = global_endpoints;

    // updates sequential range caps
    std::array<SequentialRangeCap, 2>* sequential_range_caps = const_cast<std::array<SequentialRangeCap, 2>*>(&m_sequential_range_caps);
    (*sequential_range_caps)[0].reset();
    (*sequential_range_caps)[1].reset();

    if (m_sequential_view.current.first != m_sequential_view.current.last) {
        for (const auto& [tbuffer_id, ibuffer_id, path_id, sub_path_id] : paths) {
            TBuffer& buffer = const_cast<TBuffer&>(m_buffers[tbuffer_id]);
            if (buffer.render_primitive_type != TBuffer::ERenderPrimitiveType::Triangle)
                continue;

            const Path& path = buffer.paths[path_id];
            const Path::Sub_Path& sub_path = path.sub_paths[sub_path_id];
            if (m_sequential_view.current.last <= sub_path.first.s_id || sub_path.last.s_id <= m_sequential_view.current.first)
                continue;

            // update cap for first endpoint of current range
            if (m_sequential_view.current.first > sub_path.first.s_id) {
                SequentialRangeCap& cap = (*sequential_range_caps)[0];
                const IBuffer& i_buffer = buffer.indices[ibuffer_id];
                cap.buffer = &buffer;
                cap.vbo = i_buffer.vbo;

                // calculate offset into the index buffer
                unsigned int offset = sub_path.first.i_id;
                offset += 6; // add 2 triangles for corner cap
                offset += static_cast<unsigned int>(m_sequential_view.current.first - sub_path.first.s_id) * buffer.indices_per_segment();
                if (sub_path_id == 0)
                    offset += 6; // add 2 triangles for starting cap

                // extract indices from index buffer
                std::array<IBufferType, 6> indices{ 0, 0, 0, 0, 0, 0 };
                glsafe(::glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, i_buffer.ibo));
                glsafe(::glGetBufferSubData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLintptr>((offset + 0) * sizeof(IBufferType)), static_cast<GLsizeiptr>(sizeof(IBufferType)), static_cast<void*>(&indices[0])));
                glsafe(::glGetBufferSubData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLintptr>((offset + 7) * sizeof(IBufferType)), static_cast<GLsizeiptr>(sizeof(IBufferType)), static_cast<void*>(&indices[1])));
                glsafe(::glGetBufferSubData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLintptr>((offset + 1) * sizeof(IBufferType)), static_cast<GLsizeiptr>(sizeof(IBufferType)), static_cast<void*>(&indices[2])));
                glsafe(::glGetBufferSubData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLintptr>((offset + 13) * sizeof(IBufferType)), static_cast<GLsizeiptr>(sizeof(IBufferType)), static_cast<void*>(&indices[4])));
                glsafe(::glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0));
                indices[3] = indices[0];
                indices[5] = indices[1];

                // send indices to gpu
                glsafe(::glGenBuffers(1, &cap.ibo));
                glsafe(::glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, cap.ibo));
                glsafe(::glBufferData(GL_ELEMENT_ARRAY_BUFFER, indices.size() * sizeof(IBufferType), indices.data(), GL_STATIC_DRAW));
                glsafe(::glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0));

                // extract color from render path
                size_t offset_bytes = offset * sizeof(IBufferType);
                for (const RenderPath& render_path : buffer.render_paths) {
                    if (render_path.ibuffer_id == ibuffer_id) {
                        for (size_t j = 0; j < render_path.offsets.size(); ++j) {
                            if (render_path.contains(offset_bytes)) {
                                cap.color = render_path.color;
                                break;
                            }
                        }
                    }
                }
            }

            // update cap for last endpoint of current range
            if (m_sequential_view.current.last < sub_path.last.s_id) {
                SequentialRangeCap& cap = (*sequential_range_caps)[1];
                const IBuffer& i_buffer = buffer.indices[ibuffer_id];
                cap.buffer = &buffer;
                cap.vbo = i_buffer.vbo;

                // calculate offset into the index buffer
                unsigned int offset = sub_path.first.i_id;
                offset += 6; // add 2 triangles for corner cap
                offset += static_cast<unsigned int>(m_sequential_view.current.last - 1 - sub_path.first.s_id) * buffer.indices_per_segment();
                if (sub_path_id == 0)
                    offset += 6; // add 2 triangles for starting cap

                // extract indices from index buffer
                std::array<IBufferType, 6> indices{ 0, 0, 0, 0, 0, 0 };
                glsafe(::glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, i_buffer.ibo));
                glsafe(::glGetBufferSubData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLintptr>((offset + 2) * sizeof(IBufferType)), static_cast<GLsizeiptr>(sizeof(IBufferType)), static_cast<void*>(&indices[0])));
                glsafe(::glGetBufferSubData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLintptr>((offset + 4) * sizeof(IBufferType)), static_cast<GLsizeiptr>(sizeof(IBufferType)), static_cast<void*>(&indices[1])));
                glsafe(::glGetBufferSubData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLintptr>((offset + 10) * sizeof(IBufferType)), static_cast<GLsizeiptr>(sizeof(IBufferType)), static_cast<void*>(&indices[2])));
                glsafe(::glGetBufferSubData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLintptr>((offset + 16) * sizeof(IBufferType)), static_cast<GLsizeiptr>(sizeof(IBufferType)), static_cast<void*>(&indices[5])));
                glsafe(::glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0));
                indices[3] = indices[0];
                indices[4] = indices[2];

                // send indices to gpu
                glsafe(::glGenBuffers(1, &cap.ibo));
                glsafe(::glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, cap.ibo));
                glsafe(::glBufferData(GL_ELEMENT_ARRAY_BUFFER, 6 * sizeof(IBufferType), indices.data(), GL_STATIC_DRAW));
                glsafe(::glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0));

                // extract color from render path
                size_t offset_bytes = offset * sizeof(IBufferType);
                for (const RenderPath& render_path : buffer.render_paths) {
                    if (render_path.ibuffer_id == ibuffer_id) {
                        for (size_t j = 0; j < render_path.offsets.size(); ++j) {
                            if (render_path.contains(offset_bytes)) {
                                cap.color = render_path.color;
                                break;
                            }
                        }
                    }
                }
            }

            if ((*sequential_range_caps)[0].is_renderable() && (*sequential_range_caps)[1].is_renderable())
                break;
        }
    }

    //BBS
    enable_moves_slider(!paths.empty());

#if ENABLE_GCODE_VIEWER_STATISTICS
    for (const TBuffer& buffer : m_buffers) {
        statistics->render_paths_size += SLIC3R_STDUNORDEREDSET_MEMSIZE(buffer.render_paths, RenderPath);
        for (const RenderPath& path : buffer.render_paths) {
            statistics->render_paths_size += SLIC3R_STDVEC_MEMSIZE(path.sizes, unsigned int);
            statistics->render_paths_size += SLIC3R_STDVEC_MEMSIZE(path.offsets, size_t);
        }
        statistics->models_instances_size += SLIC3R_STDVEC_MEMSIZE(buffer.model.instances.buffer, float);
        statistics->models_instances_size += SLIC3R_STDVEC_MEMSIZE(buffer.model.instances.s_ids, size_t);
        statistics->models_instances_size += SLIC3R_STDVEC_MEMSIZE(buffer.model.instances.render_ranges.ranges, InstanceVBuffer::Ranges::Range);
    }
    statistics->refresh_paths_time = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::high_resolution_clock::now() - start_time).count();
#endif // ENABLE_GCODE_VIEWER_STATISTICS
}

void GCodeViewer::render_toolpaths()
{
    const Camera& camera = wxGetApp().plater()->get_camera();
    const double zoom = camera.get_zoom();

    auto render_as_lines = [
#if ENABLE_GCODE_VIEWER_STATISTICS
        this
#endif // ENABLE_GCODE_VIEWER_STATISTICS
    ](std::vector<RenderPath>::iterator it_path, std::vector<RenderPath>::iterator it_end, GLShaderProgram& shader, int uniform_color) {
        for (auto it = it_path; it != it_end && it_path->ibuffer_id == it->ibuffer_id; ++it) {
            const RenderPath& path = *it;
            // Some OpenGL drivers crash on empty glMultiDrawElements, see GH #7415.
            assert(! path.sizes.empty());
            assert(! path.offsets.empty());
            shader.set_uniform(uniform_color, path.color);
            glsafe(::glMultiDrawElements(GL_LINES, (const GLsizei*)path.sizes.data(), GL_UNSIGNED_SHORT, (const void* const*)path.offsets.data(), (GLsizei)path.sizes.size()));
#if ENABLE_GCODE_VIEWER_STATISTICS
            ++m_statistics.gl_multi_lines_calls_count;
#endif // ENABLE_GCODE_VIEWER_STATISTICS
        }
    };

    auto render_as_triangles = [
#if ENABLE_GCODE_VIEWER_STATISTICS
        this
#endif // ENABLE_GCODE_VIEWER_STATISTICS
    ](std::vector<RenderPath>::iterator it_path, std::vector<RenderPath>::iterator it_end, GLShaderProgram& shader, int uniform_color) {
        for (auto it = it_path; it != it_end && it_path->ibuffer_id == it->ibuffer_id; ++it) {
            const RenderPath& path = *it;
            // Some OpenGL drivers crash on empty glMultiDrawElements, see GH #7415.
            assert(! path.sizes.empty());
            assert(! path.offsets.empty());
            shader.set_uniform(uniform_color, path.color);
            glsafe(::glMultiDrawElements(GL_TRIANGLES, (const GLsizei*)path.sizes.data(), GL_UNSIGNED_SHORT, (const void* const*)path.offsets.data(), (GLsizei)path.sizes.size()));
#if ENABLE_GCODE_VIEWER_STATISTICS
            ++m_statistics.gl_multi_triangles_calls_count;
#endif // ENABLE_GCODE_VIEWER_STATISTICS
        }
    };

    auto render_as_instanced_model = [
#if ENABLE_GCODE_VIEWER_STATISTICS
        this
#endif // ENABLE_GCODE_VIEWER_STATISTICS
        ](TBuffer& buffer, GLShaderProgram & shader) {
        for (auto& range : buffer.model.instances.render_ranges.ranges) {
            if (range.vbo == 0 && range.count > 0) {
                glsafe(::glGenBuffers(1, &range.vbo));
                glsafe(::glBindBuffer(GL_ARRAY_BUFFER, range.vbo));
                glsafe(::glBufferData(GL_ARRAY_BUFFER, range.count * buffer.model.instances.instance_size_bytes(), (const void*)&buffer.model.instances.buffer[range.offset * buffer.model.instances.instance_size_floats()], GL_STATIC_DRAW));
                glsafe(::glBindBuffer(GL_ARRAY_BUFFER, 0));
            }

            if (range.vbo > 0) {
                buffer.model.model.set_color(range.color);
                buffer.model.model.render_instanced(range.vbo, range.count);
#if ENABLE_GCODE_VIEWER_STATISTICS
                ++m_statistics.gl_instanced_models_calls_count;
                m_statistics.total_instances_gpu_size += static_cast<int64_t>(range.count * buffer.model.instances.instance_size_bytes());
#endif // ENABLE_GCODE_VIEWER_STATISTICS
            }
        }
    };

#if ENABLE_GCODE_VIEWER_STATISTICS
        auto render_as_batched_model = [this](TBuffer& buffer, GLShaderProgram& shader, int position_id, int normal_id) {
#else
        auto render_as_batched_model = [](TBuffer& buffer, GLShaderProgram& shader, int position_id, int normal_id) {
#endif // ENABLE_GCODE_VIEWER_STATISTICS

        struct Range
        {
            unsigned int first;
            unsigned int last;
            bool intersects(const Range& other) const { return (other.last < first || other.first > last) ? false : true; }
        };
        Range buffer_range = { 0, 0 };
        const size_t indices_per_instance = buffer.model.data.indices_count();

        for (size_t j = 0; j < buffer.indices.size(); ++j) {
            const IBuffer& i_buffer = buffer.indices[j];
            buffer_range.last = buffer_range.first + i_buffer.count / indices_per_instance;
            glsafe(::glBindBuffer(GL_ARRAY_BUFFER, i_buffer.vbo));
            if (position_id != -1) {
                glsafe(::glVertexAttribPointer(position_id, buffer.vertices.position_size_floats(), GL_FLOAT, GL_FALSE, buffer.vertices.vertex_size_bytes(), (const void*)buffer.vertices.position_offset_bytes()));
                glsafe(::glEnableVertexAttribArray(position_id));
            }
            const bool has_normals = buffer.vertices.normal_size_floats() > 0;
            if (has_normals) {
                if (normal_id != -1) {
                    glsafe(::glVertexAttribPointer(normal_id, buffer.vertices.normal_size_floats(), GL_FLOAT, GL_FALSE, buffer.vertices.vertex_size_bytes(), (const void*)buffer.vertices.normal_offset_bytes()));
                    glsafe(::glEnableVertexAttribArray(normal_id));
                }
            }

            glsafe(::glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, i_buffer.ibo));

            for (auto& range : buffer.model.instances.render_ranges.ranges) {
                const Range range_range = { range.offset, range.offset + range.count };
                if (range_range.intersects(buffer_range)) {
                    shader.set_uniform("uniform_color", range.color);
                    const unsigned int offset = (range_range.first > buffer_range.first) ? range_range.first - buffer_range.first : 0;
                    const size_t offset_bytes = static_cast<size_t>(offset) * indices_per_instance * sizeof(IBufferType);
                    const Range render_range = { std::max(range_range.first, buffer_range.first), std::min(range_range.last, buffer_range.last) };
                    const size_t count = static_cast<size_t>(render_range.last - render_range.first) * indices_per_instance;
                    if (count > 0) {
                        glsafe(::glDrawElements(GL_TRIANGLES, (GLsizei)count, GL_UNSIGNED_SHORT, (const void*)offset_bytes));
#if ENABLE_GCODE_VIEWER_STATISTICS
                        ++m_statistics.gl_batched_models_calls_count;
#endif // ENABLE_GCODE_VIEWER_STATISTICS
                    }
                }
            }

            glsafe(::glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0));

            if (normal_id != -1)
                glsafe(::glDisableVertexAttribArray(normal_id));
            if (position_id != -1)
                glsafe(::glDisableVertexAttribArray(position_id));
            glsafe(::glBindBuffer(GL_ARRAY_BUFFER, 0));

            buffer_range.first = buffer_range.last;
        }
    };

    auto line_width = [](double zoom) {
        return (zoom < 5.0) ? 1.0 : (1.0 + 5.0 * (zoom - 5.0) / (100.0 - 5.0));
    };

    const unsigned char begin_id = buffer_id(EMoveType::Retract);
    const unsigned char end_id   = buffer_id(EMoveType::Count);

    for (unsigned char i = begin_id; i < end_id; ++i) {
        TBuffer& buffer = m_buffers[i];
        if (!buffer.visible || !buffer.has_data())
            continue;

        GLShaderProgram* shader = wxGetApp().get_shader(buffer.shader.c_str());
        if (shader == nullptr)
            continue;

        shader->start_using();

        shader->set_uniform("view_model_matrix", camera.get_view_matrix());
        shader->set_uniform("projection_matrix", camera.get_projection_matrix());
        shader->set_uniform("view_normal_matrix", (Matrix3d)Matrix3d::Identity());

        if (buffer.render_primitive_type == TBuffer::ERenderPrimitiveType::InstancedModel) {
            shader->set_uniform("emission_factor", 0.25f);
            render_as_instanced_model(buffer, *shader);
            shader->set_uniform("emission_factor", 0.0f);
        }
        else if (buffer.render_primitive_type == TBuffer::ERenderPrimitiveType::BatchedModel) {
            shader->set_uniform("emission_factor", 0.25f);
            const int position_id = shader->get_attrib_location("v_position");
            const int normal_id   = shader->get_attrib_location("v_normal");
            render_as_batched_model(buffer, *shader, position_id, normal_id);
            shader->set_uniform("emission_factor", 0.0f);
        }
        else {
            const int position_id = shader->get_attrib_location("v_position");
            const int normal_id   = shader->get_attrib_location("v_normal");
            const int uniform_color = shader->get_uniform_location("uniform_color");

            auto it_path = buffer.render_paths.begin();
            for (unsigned int ibuffer_id = 0; ibuffer_id < static_cast<unsigned int>(buffer.indices.size()); ++ibuffer_id) {
                const IBuffer& i_buffer = buffer.indices[ibuffer_id];
                // Skip all paths with ibuffer_id < ibuffer_id.
                for (; it_path != buffer.render_paths.end() && it_path->ibuffer_id < ibuffer_id; ++it_path);
                if (it_path == buffer.render_paths.end() || it_path->ibuffer_id > ibuffer_id)
                    // Not found. This shall not happen.
                    continue;

                glsafe(::glBindBuffer(GL_ARRAY_BUFFER, i_buffer.vbo));
                if (position_id != -1) {
                    glsafe(::glVertexAttribPointer(position_id, buffer.vertices.position_size_floats(), GL_FLOAT, GL_FALSE, buffer.vertices.vertex_size_bytes(), (const void*)buffer.vertices.position_offset_bytes()));
                    glsafe(::glEnableVertexAttribArray(position_id));
                }
                const bool has_normals = buffer.vertices.normal_size_floats() > 0;
                if (has_normals) {
                    if (normal_id != -1) {
                        glsafe(::glVertexAttribPointer(normal_id, buffer.vertices.normal_size_floats(), GL_FLOAT, GL_FALSE, buffer.vertices.vertex_size_bytes(), (const void*)buffer.vertices.normal_offset_bytes()));
                        glsafe(::glEnableVertexAttribArray(normal_id));
                    }
                }

                glsafe(::glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, i_buffer.ibo));

                // Render all elements with it_path->ibuffer_id == ibuffer_id, possible with varying colors.
                switch (buffer.render_primitive_type)
                {
                case TBuffer::ERenderPrimitiveType::Line: {
                    glsafe(::glLineWidth(static_cast<GLfloat>(line_width(zoom))));
                    render_as_lines(it_path, buffer.render_paths.end(), *shader, uniform_color);
                    break;
                }
                case TBuffer::ERenderPrimitiveType::Triangle: {
                    render_as_triangles(it_path, buffer.render_paths.end(), *shader, uniform_color);
                    break;
                }
                default: { break; }
                }

                glsafe(::glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0));

                if (normal_id != -1)
                    glsafe(::glDisableVertexAttribArray(normal_id));
                if (position_id != -1)
                    glsafe(::glDisableVertexAttribArray(position_id));
                glsafe(::glBindBuffer(GL_ARRAY_BUFFER, 0));
            }
        }

        shader->stop_using();
    }

#if ENABLE_GCODE_VIEWER_STATISTICS
    auto render_sequential_range_cap = [this, &camera]
#else
    auto render_sequential_range_cap = [&camera]
#endif // ENABLE_GCODE_VIEWER_STATISTICS
    (const SequentialRangeCap& cap) {
        const TBuffer* buffer = cap.buffer;
        GLShaderProgram* shader = wxGetApp().get_shader(buffer->shader.c_str());
        if (shader == nullptr)
            return;

        shader->start_using();

        shader->set_uniform("view_model_matrix", camera.get_view_matrix());
        shader->set_uniform("projection_matrix", camera.get_projection_matrix());
        shader->set_uniform("view_normal_matrix", (Matrix3d)Matrix3d::Identity());

        const int position_id = shader->get_attrib_location("v_position");
        const int normal_id   = shader->get_attrib_location("v_normal");

        glsafe(::glBindBuffer(GL_ARRAY_BUFFER, cap.vbo));
        if (position_id != -1) {
            glsafe(::glVertexAttribPointer(position_id, buffer->vertices.position_size_floats(), GL_FLOAT, GL_FALSE, buffer->vertices.vertex_size_bytes(), (const void*)buffer->vertices.position_offset_bytes()));
            glsafe(::glEnableVertexAttribArray(position_id));
        }
        const bool has_normals = buffer->vertices.normal_size_floats() > 0;
        if (has_normals) {
            if (normal_id != -1) {
                glsafe(::glVertexAttribPointer(normal_id, buffer->vertices.normal_size_floats(), GL_FLOAT, GL_FALSE, buffer->vertices.vertex_size_bytes(), (const void*)buffer->vertices.normal_offset_bytes()));
                glsafe(::glEnableVertexAttribArray(normal_id));
            }
        }

        shader->set_uniform("uniform_color", cap.color);

        glsafe(::glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, cap.ibo));
        glsafe(::glDrawElements(GL_TRIANGLES, (GLsizei)cap.indices_count(), GL_UNSIGNED_SHORT, nullptr));
        glsafe(::glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0));

#if ENABLE_GCODE_VIEWER_STATISTICS
            ++m_statistics.gl_triangles_calls_count;
#endif // ENABLE_GCODE_VIEWER_STATISTICS

        if (normal_id != -1)
            glsafe(::glDisableVertexAttribArray(normal_id));
        if (position_id != -1)
            glsafe(::glDisableVertexAttribArray(position_id));

        glsafe(::glBindBuffer(GL_ARRAY_BUFFER, 0));

        shader->stop_using();
    };

    for (unsigned int i = 0; i < 2; ++i) {
        if (m_sequential_range_caps[i].is_renderable())
            render_sequential_range_cap(m_sequential_range_caps[i]);
    }
}

// ============================================================================
// NEOTKO_REALCOLOR_TAG — EViewType::RealColor: depth-peeled Beer-Lambert render
// ============================================================================
// Design: docs/WIP/REALCOLOR_VIEW/*.md. While the camera is moving, falls back to
// the ordinary render_toolpaths() (extrusion_color() already treats RealColor like
// Tool, see M1). ~250ms after the camera stops, a fixed budget of front-to-back
// depth-peel passes runs over the SAME Extrude/Wipe geometry render_toolpaths()
// draws, each pass folded into a running Beer-Lambert composite (ColorSci::
// blend_stacked's exact formula, ported to GLSL — see realcolor_accum.fs). The
// composite is cached until the fingerprint (camera/TD/slider/viewport) changes.

// NEOTKO_REALCOLOR_TAG: raised 16->64->128 — the old cap silently truncated the peel loop
// before convergence for any material near the palette's max TD (see the 1.3->1.8 margin fix
// and the min_layer_h floor below for why), baking in a permanent "ghost transparency" on
// genuinely-thick same-color regions instead of reading as solid. With the 0.05mm min_layer_h
// floor, a real observed case (TD=2.01mm) needs ~73 passes to converge — 64 still clamped it.
// User explicitly doesn't care about render time here, so this is generous headroom, not a
// tight tuning — see n_max's own comment for the exact math.
static constexpr int REALCOLOR_N_MAX = 128;
static constexpr int REALCOLOR_DEBOUNCE_MS = 250;
// NEOTKO_REALCOLOR_TAG: peel/accum FBOs render at REALCOLOR_SUPERSAMPLE x linear resolution,
// downsampled with a box filter only at the final present pass (see realcolor_present.fs).
// Root cause: the default framebuffer gets 4x MSAA (OpenGLManager::create_wxglcanvas,
// WX_GL_SAMPLE_BUFFERS/SAMPLES), but the peel/accum FBOs are plain single-sample GL_TEXTURE_2D
// — sub-pixel-wide toolpath geometry (thin ColorStitch/PathBlend lines) can miss every pixel's
// single sample point entirely and never get rasterized at all, while foreshortening at grazing
// view angles widens the same geometry past a pixel and it reappears (matches what was observed
// empirically). Supersampling is the simple, GL-version-portable fix — costs ~4x VRAM/fill-rate
// per SS=2 step, but the user explicitly doesn't care about render time for this view.
static constexpr int REALCOLOR_SUPERSAMPLE = 2;

// NEOTKO_REALCOLOR_TAG s166 (item 3): screen-space AO kernel constants for realcolor_present.fs
// — C++ constants first (same pattern as REALCOLOR_N_MAX/SUPERSAMPLE above), not a user setting
// yet. Radius is in SUPERSAMPLED pixels (the AO kernel samples peel_depth_tex[0]/
// peel_normal_tex[0], which live at REALCOLOR_SUPERSAMPLE x resolution, see ensure_realcolor_fbos).
static constexpr float REALCOLOR_AO_RADIUS_PX = 4.0f;
static constexpr float REALCOLOR_AO_STRENGTH = 0.35f;

// NEOTKO_PHOTOMODE_TAG s253 — MAPA DE SOMBRAS DE REALCOLOR.
//
// Fuerza de la sombra: por debajo de la de shells (0.55) a propósito. Aquí el ocluyente es la malla
// IDEAL y el receptor son los cordones reales, o sea que la sombra es una aproximación de otra
// superficie; una sombra suave perdona los desajustes de esa aproximación, una dura los subraya.
static constexpr float REALCOLOR_SHADOW_STRENGTH = 0.45f;
// Sesgo por normal, en mm de mundo. Se suma al tamaño del téxel: el téxel cubre el error de
// resolución del mapa, y este término cubre lo OTRO, que es lo específico de aquí — que ocluyente y
// receptor son superficies distintas separadas por el relieve del cordón. Un cordón típico asoma
// ~0.1-0.2 mm sobre su vecino; 0.30 deja margen sin despegar la sombra visiblemente.
static constexpr float REALCOLOR_SHADOW_BEAD_BIAS_MM = 0.30f;

// NEOTKO_PHOTOMODE_TAG s253: sombras de contacto de RealColor — el razonamiento completo está en
// compute_contact_shadow() (realcolor_present.fs). Aquí sólo los números, junto a los del AO porque
// son hermanos: los dos son post-proceso de pantalla sobre las mismas texturas de profundidad y
// normal, y ninguno de los dos es un ajuste de usuario.
//
// El ALCANCE es corto a propósito y es el número que más importa. shells_lit usa 6 mm, que barre una
// pieza entera vista de lejos; aquí lo que se busca es el escalón de un texto grabado o el borde de
// un voladizo, que mide décimas de milímetro. Con un alcance largo sobre un campo de cordones la
// marcha encuentra ocluyentes por todas partes y el resultado es ruido, no sombra.
//
// 🚫 APAGADA (fuerza 0) EN s253, POR DECISIÓN CONJUNTA CON EL USUARIO — Y EL PORQUÉ VALE MÁS QUE EL
// CÓDIGO, ASÍ QUE NO SE BORRA:
//
// Se escribió para dar la sombra de un texto sobre su propia cara y no funcionó. Dos causas, una
// mía (la inversa de la proyección, ver más abajo en el envío de u_inv_proj) y una del terreno:
// **esta superficie es un campo de medios cilindros, y la corrugación derrota a cualquier técnica
// de pantalla que compare un píxel con su vecino.** Al subir los filtros lo bastante para que el
// cordón de al lado dejara de contar como ocluyente, dejaban de contar también las letras — porque
// el sesgo necesario era del mismo orden que el detalle buscado. No hay ventana entre las dos.
//
// Es la SEGUNDA vez que esta misma propiedad tumba la misma familia de soluciones: la primera fue
// el SSS de pantalla (s251c, ver la nota de u_light_wrap en realcolor_peel.vs). Ya no es mala
// suerte, es una característica de RealColor que conviene dar por sabida antes de intentar la
// tercera.
//
// El relevo lo coge el mapa de sombras (REALCOLOR_SHADOW_* aquí al lado), que no compara vecinos y
// además da la sombra larga, que era lo que el usuario pedía en realidad. Se deja todo escrito y a
// fuerza 0 —bit-idéntico a no tenerlo— en vez de borrarlo: el código es correcto y barato de
// reencender si algún día se quiere el matiz de contacto CORTO encima del mapa.
static constexpr float REALCOLOR_SSCS_LENGTH_MM    = 1.2f;
static constexpr float REALCOLOR_SSCS_THICKNESS_MM = 1.0f;
static constexpr float REALCOLOR_SSCS_STRENGTH     = 0.0f;

// NEOTKO_REALCOLOR_TAG s166 (item 4): render_shells() Phong+SSAO path constants — mirrors the
// pattern above, native-canvas-resolution radius (no supersampling for shells, see
// ShellsAOCache). Debug-gated (NeoDebug::REALCOLOR) — see render_shells().
static constexpr float SHELLS_AO_RADIUS_PX = 6.0f;
static constexpr float SHELLS_AO_STRENGTH = 0.35f;
// NEOTKO_SMOOTHNORMALS_TAG s229: tangent-plane tolerance for the AO self-occlusion test,
// in mm of view depth. See ao_sample() in shells_lit.fs.
static constexpr float SHELLS_AO_BIAS_MM = 0.05f;
static const ColorRGBA SHELLS_SHADOW_COLOR = ColorRGBA(0.f, 0.f, 0.f, 0.25f);

// NEOTKO_SHADOW_TAG s229 — realistic cast shadows, see
// docs/FUTURE/SHADOWS_REALISTIC_CAST_RESEARCH.md. Constants in C++ first, same pattern as the AO
// above; if they end up needing fine iteration the "RealColor Tuning" panel is the established
// place for live sliders (with s165's lesson: plain-language labels, not graphics-engine jargon).
//
// Fase 1 — screen-space contact shadows (SSCS). Marched through the existing shells G-buffer, so
// the range is deliberately short: this is the "part resting on part" term, not the long cast.
static constexpr float SHELLS_SSCS_LENGTH_MM    = 6.0f;
static constexpr float SHELLS_SSCS_THICKNESS_MM = 4.0f;
static constexpr float SHELLS_SSCS_STRENGTH     = 0.5f;

// Fase 2 — directional shadow map. The world-space key light direction is LIGHT_TOP_DIR, the same
// constant every lighting shader in the project uses AND the same one shells_shadow.vs already
// projects the bed contact shadow along — so the new object shadow agrees with the old bed shadow
// instead of contradicting it (config C3 of the study §2: the Phong stays camera-attached, only the
// shadow gets a fixed world light).
static const Vec3d SHADOW_LIGHT_WORLD_DIR = Vec3d(-0.4574957, 0.4574957, 0.7624929).normalized();

// NEOTKO_PHOTOMODE_TAG s242: the light is no longer a constant everywhere — Photo Mode aims it.
// Every consumer of the key light's WORLD direction goes through here so there is exactly one
// place that decides, and so "Photo Mode off" provably returns the original constant.
//
// ⚠️ Note what this does NOT do: the shading in shells_lit.vs is camera-attached (config C3), so
// the view-space direction the Phong uses is derived per frame from this vector rather than being
// this vector. See photo_light_dir_view() below — mixing the two spaces up is the single easiest
// way to break this feature, and the reason both are named for their space.
static Vec3d photo_key_dir_world()
{
    const PhotoModeState& pm = photo_mode();
    if (!pm.active || !pm.key.enabled)
        return SHADOW_LIGHT_WORLD_DIR;
    return pm.key.dir_world();
}

// World -> view for a DIRECTION. The view matrix is rigid (rotation + translation), so its linear
// block is a pure rotation and doubles as the normal matrix; no inverse-transpose needed.
static Vec3f photo_dir_to_view(const Camera& camera, const Vec3d& dir_world)
{
    return (camera.get_view_matrix().linear() * dir_world).normalized().cast<float>();
}

// Pushes every lighting uniform shells_lit.{vs,fs} now declares.
//
// With Photo Mode inactive this sends the ORIGINAL constants verbatim: LIGHT_TOP_DIR /
// LIGHT_FRONT_DIR as VIEW-space vectors (that is what they always were in the .vs), the old
// diffuse/specular/shininess numbers, a rim light with diffuse 0.0, and white tints. That is what
// makes the off state bit-identical rather than merely similar.
static void photo_set_light_uniforms(GLShaderProgram* shader, const Camera& camera)
{
    const PhotoModeState& pm = photo_mode();

    // View-space aims. Off => the literal constants the shader used to hold.
    Vec3f key_view   = Vec3f(LIGHT_TOP_DIR_DEFAULT[0],   LIGHT_TOP_DIR_DEFAULT[1],   LIGHT_TOP_DIR_DEFAULT[2]);
    Vec3f fill_view  = Vec3f(LIGHT_FRONT_DIR_DEFAULT[0], LIGHT_FRONT_DIR_DEFAULT[1], LIGHT_FRONT_DIR_DEFAULT[2]);
    Vec3f rim_view   = key_view;   // never read while rim diffuse is 0
    Vec3f key_world  = Vec3f(LIGHT_TOP_DIR_DEFAULT[0],   LIGHT_TOP_DIR_DEFAULT[1],   LIGHT_TOP_DIR_DEFAULT[2]);

    float key_diffuse  = LIGHT_TOP_DIFFUSE_DEFAULT;
    float fill_diffuse = LIGHT_FRONT_DIFFUSE_DEFAULT;
    float rim_diffuse  = 0.0f;
    float key_spec     = LIGHT_TOP_SPECULAR_DEFAULT;
    float amb_ground   = AMBIENT_GROUND_DEFAULT;
    float amb_sky      = AMBIENT_SKY_DEFAULT;
    float fres_pow     = FRESNEL_POWER_DEFAULT;
    float fres_str     = FRESNEL_STRENGTH_DEFAULT;

    Vec3f key_tint(1.0f, 1.0f, 1.0f), fill_tint(1.0f, 1.0f, 1.0f), rim_tint(1.0f, 1.0f, 1.0f);

    if (pm.active) {
        // Authored in WORLD space (drag the light, orbit the camera, the light stays put in the
        // room) and converted here — the opposite of the inherited camera-pinned convention.
        const Vec3d kw = pm.key.dir_world();
        key_world = kw.normalized().cast<float>();
        key_view  = photo_dir_to_view(camera, kw);
        fill_view = photo_dir_to_view(camera, pm.fill.dir_world());
        rim_view  = photo_dir_to_view(camera, pm.rim.dir_world());

        key_diffuse  = pm.key.enabled  ? pm.key.intensity  : 0.0f;
        fill_diffuse = pm.fill.enabled ? pm.fill.intensity : 0.0f;
        rim_diffuse  = pm.rim.enabled  ? pm.rim.intensity  : 0.0f;
        key_spec     = pm.key_specular;
        amb_ground   = pm.ambient_ground;
        amb_sky      = pm.ambient_sky;
        fres_pow     = pm.fresnel_power;
        fres_str     = pm.fresnel_strength;

        key_tint  = Vec3f(pm.key.tint[0],  pm.key.tint[1],  pm.key.tint[2]);
        fill_tint = Vec3f(pm.fill.tint[0], pm.fill.tint[1], pm.fill.tint[2]);
        rim_tint  = Vec3f(pm.rim.tint[0],  pm.rim.tint[1],  pm.rim.tint[2]);
    }

    shader->set_uniform("u_light_key_dir_view",   key_view);
    shader->set_uniform("u_light_key_dir_world",  key_world);
    shader->set_uniform("u_light_key_diffuse",    key_diffuse);
    shader->set_uniform("u_light_key_specular",   key_spec);
    shader->set_uniform("u_light_key_tint",       key_tint);

    shader->set_uniform("u_light_fill_dir_view",  fill_view);
    shader->set_uniform("u_light_fill_diffuse",   fill_diffuse);
    shader->set_uniform("u_light_fill_tint",      fill_tint);

    shader->set_uniform("u_light_rim_dir_view",   rim_view);
    shader->set_uniform("u_light_rim_diffuse",    rim_diffuse);
    shader->set_uniform("u_light_rim_tint",       rim_tint);

    shader->set_uniform("u_ambient_ground",       amb_ground);
    shader->set_uniform("u_ambient_sky",          amb_sky);
    shader->set_uniform("u_fresnel_power",        fres_pow);
    shader->set_uniform("u_fresnel_strength",     fres_str);
}
static constexpr int   SHADOW_MAP_RES = 2048;
static constexpr float SHADOW_MAP_STRENGTH = 0.55f;
// Slope-scaled depth bias, in normalized [0,1] depth units of the light's ortho frustum.
static constexpr float SHADOW_BIAS_MIN = 0.0006f;
static constexpr float SHADOW_BIAS_MAX = 0.0035f;
// Normal-offset bias expressed in shadow-map texels (converted to world mm per frame, once the
// ortho extent is known) — the robust half of the acne fix, see shells_lit.vs.
static constexpr float SHADOW_MAP_NORMAL_OFFSET_TEXELS = 1.5f;
// Padding added around the scene bbox when fitting the light frustum, so a caster sitting exactly
// on the boundary doesn't get clipped out of the map.
static constexpr double SHADOW_FIT_MARGIN_MM = 5.0;

// NEOTKO_REALCOLOR_TAG s214 (PBR item 3, docs/WIP/REALCOLOR_VIEW/09_HDR_ENVIRONMENT_PLAN.md):
// procedural equirect environment texture sizes. Mirror stays sharp (used for the specular/rim
// reflection); irradiance is deliberately tiny — every one of its texels is itself an average of
// REALCOLOR_ENV_IRRADIANCE_SUPERSAMPLE^2 sub-samples of the same generator, approximating a
// diffuse convolution without writing a real blur pass.
static constexpr int REALCOLOR_ENV_MIRROR_W = 128;
static constexpr int REALCOLOR_ENV_MIRROR_H = 64;
static constexpr int REALCOLOR_ENV_IRRADIANCE_W = 16;
static constexpr int REALCOLOR_ENV_IRRADIANCE_H = 8;
static constexpr int REALCOLOR_ENV_IRRADIANCE_SUPERSAMPLE = 4;

// NEOTKO_REALCOLOR_TAG s214: 3 fixed "studio softbox" lights, not exposed as sliders this
// session (see 09_HDR_ENVIRONMENT_PLAN.md "fuera de alcance") — dot-product falloff (not
// UV/great-circle distance) so there's no seam at the equirect wrap boundary. `tint` is a plain
// Vec3f, NOT ColorRGB — ColorRGB's constructor/setters clamp to [0,1] on every write, which
// would silently cap the intentionally-HDR-ish light intensities (>1.0) before they even reach
// the accumulator below.
struct RealColorStudioLight { Vec3f dir; float cos_radius; float intensity; Vec3f tint; };
static const RealColorStudioLight REALCOLOR_STUDIO_LIGHTS[3] = {
    { Vec3f(-0.55f, 0.62f, 0.56f).normalized(), std::cos(18.0f * float(M_PI) / 180.0f), 1.6f, Vec3f(1.00f, 0.97f, 0.90f) }, // key, warm
    { Vec3f( 0.60f, 0.45f, 0.40f).normalized(), std::cos(24.0f * float(M_PI) / 180.0f), 0.9f, Vec3f(0.85f, 0.92f, 1.00f) }, // fill, cool
    { Vec3f( 0.05f,-0.35f,-0.85f).normalized(), std::cos(32.0f * float(M_PI) / 180.0f), 0.4f, Vec3f(0.90f, 0.90f, 0.95f) }, // subtle rim/under
};

// NEOTKO_REALCOLOR_TAG s214: equirect (u,v) -> color. v=0 is straight up (sky), v=1 straight
// down (ground). Pure function, no GL state — called both for the sharp mirror texture and
// (supersampled) for the irradiance one.
//
// 🚨 NEOTKO_REALCOLOR_TAG s243 (F3) — NO "ARREGLAR" EL EJE DE AQUÍ. Es la mitad de un par, y la
// otra mitad ya se corrigió. Léelo entero antes de tocar un `.y`.
//
// El bug de s242 era que equirect_uv() (realcolor_peel.fs) mapeaba dirección -> (u,v) usando
// dir.y como arriba, cuando los vectores le llegan en espacio MUNDO y este mundo es Z-arriba: el
// entorno salía girado 90°. Se arregló ALLÍ, y sólo allí. Esta función NO trabaja con direcciones
// de mundo: recibe (u,v) y decide de qué color es esa celda; el `dir` que construye abajo es
// interno, sólo para evaluar REALCOLOR_STUDIO_LIGHTS contra la celda.
//
// La composición de los dos mapeos (shader Z-arriba, este Y-arriba) da exactamente:
//     dir_interno = (D.x, D.z, D.y)   para una dirección de mundo D
// es decir, un intercambio limpio de Y y Z. Lo que significa: la tabla de luces de abajo está
// escrita en un modelo mental Y-arriba (que es como se escriben las tablas de luces de estudio de
// toda la vida, y como se escribió en s214), y ese Y-arriba AHORA cae sobre el arriba real del
// mundo. Una luz con +y grande en la tabla ilumina desde encima de la cama, que es lo que su
// nombre dice. Está bien así.
//
// Si además se "corrigiera" esta función a Z-arriba, los dos cambios se cancelarían y el entorno
// volvería a estar girado 90°, pero ya sin ninguna nota que lo explicara. Ver la nota larga en
// 140/realcolor_peel.fs y docs/WIP/REALCOLOR_PSEUDOREALISTIC.md.
// Returns unclamped linear RGB (see the Vec3f note above) — callers clamp to [0,1] only once,
// at final byte-pack time.
static Vec3f realcolor_env_sample(float u, float v, const GCodeViewer::RealColorTuning& tuning)
{
    const float theta = (u - 0.5f) * 2.0f * float(M_PI);
    const float phi = (0.5f - v) * float(M_PI);
    const float y = std::sin(phi);
    const float r = std::cos(phi);
    const Vec3f dir(r * std::cos(theta), y, r * std::sin(theta));

    const float sky_mix = std::clamp(y * 0.5f + 0.5f, 0.0f, 1.0f); // 0=ground, 1=sky
    Vec3f color = Vec3f::Zero();
    for (int c = 0; c < 3; ++c) {
        const float ground = tuning.ambient_ground * tuning.ambient_ground_tint[c];
        const float sky = tuning.ambient_sky * tuning.ambient_sky_tint[c];
        color[c] = ground + (sky - ground) * sky_mix;
    }

    for (const RealColorStudioLight& light : REALCOLOR_STUDIO_LIGHTS) {
        const float cos_angle = dir.dot(light.dir);
        const float w = std::clamp((cos_angle - (light.cos_radius - 0.05f)) / 0.05f, 0.0f, 1.0f);
        const float smooth_w = w * w * (3.0f - 2.0f * w); // smoothstep
        color += (smooth_w * light.intensity) * light.tint;
    }
    return color;
}

// NEOTKO_REALCOLOR_TAG s243 (F4 = A4+A5 de docs/WIP/REALCOLOR_PSEUDOREALISTIC.md): acabado por
// tipo de superficie. Devuelve (brillo, rugosidad) para el u_finish de realcolor_peel.fs.
//
// LA TESIS (A4): un stTop de sólido monotónico no refleja como un perímetro externo, y ninguno de
// los dos como un bridge. El `role` ya viaja en el Path, o sea que esto no cuesta un solo dato
// nuevo: es leer algo que ya está ahí y dejar de tirarlo. Sin esto la pieza entera parece un solo
// material, que es la mitad de por qué un render "se ve render".
//
// A5 va incrustado aquí en vez de en su propia función: la primera capa sale aplastada contra el
// bed y con acabado casi especular (o texturizada, si el bed lo es), y eso es un caso particular
// de "acabado por superficie", no un sistema aparte. Se detecta por Z, no por role — no existe un
// erFirstLayer.
//
// ⚠️ Estos números NO están medidos, son un punto de partida razonable para calibrar a ojo contra
// una foto (que es exactamente el flujo que ya documenta td_scale). No los defiendo como física;
// el orden relativo entre roles sí, los valores absolutos no. finish_strength=0 los apaga todos.
// NEOTKO_REALCOLOR_TAG s251b: `mat_finish` es el acabado del FILAMENTO de este path
// (gloss_mul, rough_offset, aniso_mul), ver RealColorMaterials::finish. Se aplica al final, DESPUÉS
// de la tabla por role y DESPUÉS de finish_strength, y por un motivo concreto: el material y el
// role son dos preguntas independientes ("¿de qué está hecho?" y "¿cómo se depositó?") y el
// resultado tiene que conservar las dos. Un bridge en PLA mate sigue siendo más rugoso que un top
// en PLA mate; los dos son más rugosos que sus equivalentes en silk.
//
// El neutro (1.0, 0.0, 1.0) devuelve exactamente lo que devolvía antes de s251b.
static std::array<float, 2> realcolor_surface_finish(ExtrusionRole role, bool is_first_layer,
                                                     const GCodeViewer::RealColorTuning& tuning,
                                                     const std::array<float, 3>& mat_finish)
{
    // (brillo, rugosidad). Neutro = (1.0, 0.0), que es literalmente el comportamiento pre-s243:
    // brillo sin escalar y reflejo 100% del mapa nítido.
    //
    // 🔑 s243c — LOS VALORES SE SEPARARON tras la prueba del usuario. La tabla original ponía
    // erExternalPerimeter en gloss 1.00 y erTopSolidInfill en 1.10, o sea PEGADOS al neutro (1.00).
    // Como esos dos son justo lo que se ve de un objeto por fuera, mover el slider no cambiaba
    // nada... salvo en la torre de purga, el único rol de la escena que estaba lejos del neutro
    // (0.40). El usuario lo cazó exactamente así: "lo único que cambia es el wipetower". Es la
    // lección de siempre en versión material: un parámetro que sólo se aparta del neutro en los
    // casos que nadie mira es un parámetro que no existe.
    //
    // Ahora el recorrido de rugosidad entre los roles VISIBLES (top 0.15 / perímetro 0.40 /
    // infill 0.65) es lo bastante ancho como para que se note, que es lo que hace falta para
    // poder calibrarlo a ojo contra una foto.
    float gloss = 0.85f;
    float roughness = 0.50f;

    switch (role) {
    // Ironing pasa la boquilla caliente por encima aplanando: es la superficie más lisa que
    // produce una FDM. El extremo liso de la escala.
    case erIroning:                { gloss = 1.60f; roughness = 0.05f; break; }
    // Tops sólidos: monotónico, líneas paralelas y bien empaquetadas. Lisos, y son la cara que
    // más superficie ocupa mirando una pieza desde arriba — tienen que separarse del neutro.
    case erTopSolidInfill:         { gloss = 1.35f; roughness = 0.15f; break; }
    case erPenultimateInfill:      { gloss = 1.20f; roughness = 0.25f; break; }
    // Perímetro externo: la pared que se ve, con su costura de capas. Ni pulido ni mate — pero
    // NO puede valer exactamente el neutro, o el knob no hace nada sobre él (ese era el bug).
    case erExternalPerimeter:      { gloss = 1.05f; roughness = 0.40f; break; }
    case erPerimeter:              { gloss = 0.90f; roughness = 0.50f; break; }
    case erSolidInfill:
    case erBottomSurface:          { gloss = 0.85f; roughness = 0.45f; break; }
    case erInternalInfill:         { gloss = 0.70f; roughness = 0.65f; break; }
    // Bridges y overhangs: extrusión tendida en el aire, se descuelga y se enfría estirada.
    // Rugosa y apagada — es la superficie que más obviamente NO brilla en una pieza real.
    case erBridgeInfill:
    case erInternalBridgeInfill:
    case erOverhangPerimeter:      { gloss = 0.45f; roughness = 0.95f; break; }
    case erGapFill:                { gloss = 0.60f; roughness = 0.75f; break; }
    // Andamiaje: soporte, falda, borde, torre. Mal formado a propósito, mate del todo.
    case erSupportMaterial:
    case erSupportMaterialInterface:
    case erSupportTransition:
    case erSkirt:
    case erBrim:
    case erWipeTower:              { gloss = 0.40f; roughness = 0.90f; break; }
    default:                       break;
    }

    // A5: la primera capa manda sobre el role. Aplastada contra una placa lisa sale casi
    // especular, y es de las cosas que más sensación de "esto lo reconozco" producen.
    if (is_first_layer) {
        gloss = std::max(gloss, 1.35f);
        roughness = std::min(roughness, 0.08f);
    }

    // Interpolación global hacia el neutro — ver RealColorTuning::finish_strength.
    const float k = std::clamp(tuning.finish_strength, 0.0f, 1.0f);
    gloss     = 1.0f + (gloss - 1.0f) * k;
    roughness = roughness * k;

    // NEOTKO_REALCOLOR_TAG s251b: y ahora el MATERIAL, encima de todo lo anterior.
    //
    // ⚠️ VA DESPUÉS DE finish_strength A PROPÓSITO, y la diferencia importa. finish_strength es el
    // A/B del sistema por role: a 0 todos los roles colapsan al neutro. Si el material se aplicase
    // antes, finish_strength también lo apagaría — y entonces poner un filamento en Mate no haría
    // nada en cuanto alguien bajase ese slider, sin ninguna relación evidente entre las dos cosas.
    // Aplicado después, el material sigue mandando aunque la distinción por superficie esté a cero:
    // son dos ejes independientes y se comportan como tales.
    gloss = std::max(0.0f, gloss * mat_finish[0]);
    // Suma, no multiplica — ver la nota de RealColorMaterials::finish sobre por qué multiplicar una
    // magnitud acotada aplastaría las diferencias entre roles justo en los materiales mate.
    roughness = std::clamp(roughness + mat_finish[1], 0.0f, 1.0f);

    return { gloss, roughness };
}

// NEOTKO_REALCOLOR_TAG s249 (vías 1 y 2 de docs/FUTURE/REALCOLOR_SWELL_WITHOUT_EXPANSION_PLAN.md):
// hinchado de la extrusión resuelto POR PATH. Devuelve (flancos, vertical) en mm de mundo para el
// u_swell_mm de realcolor_peel.vs.
//
// LO QUE CAMBIA RESPECTO A s243: el swell era un único vec2 para toda la escena, puesto una vez
// por pasada de peel. Ahora se resuelve aquí con el ancho, la altura y el role del path concreto
// que se va a dibujar. La parte absoluta sigue existiendo y sigue mandando si las k están a 0 —
// esto es aditivo, no un reemplazo.
//
// 🚨 POR SUB-DRAW, NO POR RenderPath. Un RenderPath agrupa SÓLO por color
// (RenderPathPropertyEqual) y mezcla dentro del mismo lote paths de alturas, anchos y roles
// distintos. Leer esto una vez por RenderPath daría un valor promediado y silenciosamente falso —
// es exactamente el bug que path_ids[] vino a arreglar para u_thickness, y que u_finish ya evitó.
//
// ⚠️ NO se toca el shader (ni el gemelo 110/ ni el 140/): el uniform ya existía y ya llegaba, sólo
// cambia QUIÉN calcula su valor y cada cuánto se manda. Es deliberado — los dos gemelos no tienen
// el mismo reparto interno y en macOS sólo se carga el 110, así que todo lo que se pueda resolver
// en C++ es una divergencia menos que no se puede validar.
//
// Toma los campos sueltos y no el Path porque GCodeViewer::Path es privado — mismo patrón que
// realcolor_surface_finish(), que ya recibe el role suelto por lo mismo.
static std::array<float, 2> realcolor_swell_mm(float path_width, float path_height, ExtrusionRole role,
                                               const GCodeViewer::RealColorTuning& tuning)
{
    // Parte absoluta (s243) + parte proporcional (s249). Con width/height a 0 — que es lo que
    // traen los movimientos sin extrusión — la proporcional aporta 0 y queda el valor de s243.
    float lateral  = tuning.swell_lateral_mm  + tuning.swell_lateral_k  * path_width;
    float vertical = tuning.swell_vertical_mm + tuning.swell_vertical_k * path_height;

    // Vía 2: la silueta. El hinchado lateral existe para cerrar el hueco contra el cordón vecino;
    // en el borde expuesto al aire no hay vecino ni hueco, y lo único que hace es mover el
    // contorno de la pieza hacia fuera. El perímetro externo (y el de voladizo, que es el mismo
    // perímetro externo tendido sobre aire) ES ese borde. Sólo afecta a los flancos: la cara de
    // arriba de un perímetro externo sí tiene vecino, el propio perímetro de la capa siguiente.
    if (role == erExternalPerimeter || role == erOverhangPerimeter)
        lateral *= std::max(tuning.swell_external_scale, 0.0f);

    return { std::max(lateral, 0.0f), std::max(vertical, 0.0f) };
}

// NEOTKO_REALCOLOR_TAG s251 (Fase 0 de docs/FUTURE/REALCOLOR_ANISOTROPIC_SHEEN_PLAN.md):
// resuelve el acumulador de eje de un Path (ver Path::bead_axis_acc en GCodeViewer.hpp) al eje
// unitario que consume el u_bead_axis de realcolor_peel.vs. Devuelve (Tx, Ty, confianza) en XY de
// MUNDO, con confianza 0..1. Con confianza 0 el eje devuelto es (0,0) y el shader se apaga solo.
//
// EL PASO CLAVE — deshacer el ángulo duplicado. El acumulador vive en 2θ (que es lo que permite
// promediar ejes sin que un zigzag se cancele); aquí hay que volver a θ. El medio ángulo sale sin
// trigonometría de las identidades de siempre:
//     cos θ = sqrt((1 + cos 2θ) / 2)          sin θ = sin 2θ / (2 cos θ)
// Se elige la raíz con cos θ ≥ 0 porque el signo de un EJE es arbitrario por definición (T y −T
// son el mismo eje) y el lóbulo de Kajiya-Kay sólo usa (T·L) y (T·V) al cuadrado — o sea que el
// signo no llega a la imagen. Cuando cos θ ≈ 0 (eje a 90°, cordones en Y) se toma el límite
// directamente en vez de dividir por casi cero.
//
// ⚠️ Se resuelve por SUB-DRAW y por FRAME, así que tiene que ser O(1) — y lo es: una división, una
// raíz y poco más, del mismo orden que realcolor_swell_mm(). Lo caro (recorrer los segmentos) ya
// se pagó UNA vez durante la carga. Recorrer aquí los movimientos del Path sería el error clásico:
// son 8-14 pasadas de peel × supersample 2, cada frame.
//
// Toma el acumulador suelto y no el Path porque GCodeViewer::Path es privado — mismo patrón que
// realcolor_swell_mm() y realcolor_surface_finish().
static std::array<float, 3> realcolor_bead_axis(const Vec3f& acc)
{
    const float w = acc.z();
    if (w <= 1e-6f)
        return { 0.0f, 0.0f, 0.0f }; // Path sin longitud en XY: no hay eje que dar

    // Vector medio en el plano del ángulo duplicado. Su MÓDULO es la confianza: 1 = todos los
    // segmentos comparten eje, 0 = repartidos por igual (un bucle cerrado).
    const float c2 = acc.x() / w;
    const float s2 = acc.y() / w;
    const float conf = std::min(std::sqrt(c2 * c2 + s2 * s2), 1.0f);
    if (conf <= 1e-4f)
        return { 0.0f, 0.0f, 0.0f };

    // Normalizado ANTES del medio ángulo: las identidades de arriba valen sobre el vector
    // unitario, no sobre el promedio sin normalizar (si no, la confianza se colaría dentro del
    // ángulo y torcería el eje además de atenuarlo).
    const float c2n = c2 / conf;
    const float s2n = s2 / conf;

    const float cos_t = std::sqrt(std::max(0.5f * (1.0f + c2n), 0.0f));
    const float sin_t = (cos_t > 1e-4f) ? (s2n / (2.0f * cos_t))
                                        : 1.0f; // cos 2θ ≈ −1 ⇒ θ ≈ ±90°, eje a lo largo de Y
    return { cos_t, sin_t, conf };
}

// NEOTKO_REALCOLOR_TAG: the accumulator's seed color (what shows through any transmittance
// left unconsumed after REALCOLOR_N_MAX passes) used to live here as a constexpr — it's now
// m_realcolor_tuning.accum_seed_gray (GCodeViewer.hpp), live-tunable via the debug panel in
// render_toolpaths_realcolor(). Linear-space RGB (this whole pipeline works in linear, see
// srgb_to_linear/linear_to_srgb in realcolor_accum.fs/realcolor_present.fs).

// NEOTKO_PHOTOMODE_TAG s253 (P0): ver la declaración en GCodeViewer.hpp para por qué esto es una
// función y no dos lecturas sueltas de m_realcolor_tuning.
//
// Fuera del modo foto devuelve tal cual las dos constantes históricas ⇒ imagen bit-idéntica a s252.
//
// 🔑 EL ENGANCHE DE PHOTO MODE ESTÁ AQUÍ Y SÓLO AQUÍ, y va condicionado a que el modo sea **del
// canvas de Preview**. Sin esa segunda condición, encender el modo foto en Prepare cambiaría en
// silencio la iluminación del visor de gcode — el clásico flag global que se queda pegado, del que
// el árbol ya tiene dos avisos escritos (PartPlateList::render_logo_suppressed).
//
// ⚠️ SÓLO SE TOMA LA DIRECCIÓN, NO LA INTENSIDAD, y esto es una decisión, no una fase a medias.
// Las intensidades de RealColor (light_key = 0.384, light_fill = 0.197) no son un gusto: son el
// reparto de energía que s251c calculó para que la simulación de color siga siendo creíble. Las de
// PhotoLight son las viejas de shells_lit (0.48 / 0.18) y pisarlas al entrar en el modo cambiaría
// el brillo de golpe sin que el usuario haya tocado nada — justo la frontera "cosmético vs verdad
// del color" que el usuario marcó en s253. Girar la luz reordena las sombras propias; cambiar
// cuánta hay altera lo que la vista promete predecir. Si más adelante se quiere exponer, que sea
// un mando explícito del panel del modo y con su aviso, no un efecto lateral de entrar.
void GCodeViewer::realcolor_light_dirs(Vec3f& key_dir_world, Vec3f& fill_dir_world) const
{
    const PhotoModeState& pm = photo_mode();
    if (pm.active && pm.owner == PhotoOwner::Preview) {
        // PhotoLight::enabled se ignora aquí, y es coherente con lo de arriba: apagar una luz es
        // poner su intensidad a 0, y la intensidad no se está tomando. Si se respetase `enabled`
        // sin poder tocar la intensidad, una luz "apagada" acabaría siendo una luz cenital con la
        // misma fuerza — peor que no hacer nada. Entra cuando entre la intensidad.
        key_dir_world  = pm.key.dir_world().cast<float>();
        fill_dir_world = pm.fill.dir_world().cast<float>();
        return;
    }

    // 7-nov-2026 (REALCOLOR_MODEL_REVIEW_7NOV §4) — luz «impresora» (las dos barras LED de la U1, pared derecha),
    // la misma que usa la Lupa y RealView: así visor, Lupa y pieza se comparan con la misma luz.
#if NEOTKO_PRIVATE_GUI
    if (m_realcolor_u1_light > 0) {
        // derecha = las barras LED de la U1 (pared +X); izquierda = espejo en X; dos lados = principal a la derecha
        // y relleno en el espejo izquierdo (RealColor solo tiene dos luces).
        const Vec3f L1(0.775f, -0.383f, 0.502f), L2(0.824f, 0.194f, 0.533f);
        auto mx = [](const Vec3f& v) { return Vec3f(-v.x(), v.y(), v.z()); };
        switch (m_realcolor_u1_light) {
        case 2:  key_dir_world = mx(L1).normalized(); fill_dir_world = mx(L2).normalized(); break;
        case 3:  key_dir_world = L1.normalized();     fill_dir_world = mx(L1).normalized(); break;
        default: key_dir_world = L1.normalized();     fill_dir_world = L2.normalized();     break;
        }
        return;
    }
#endif

    const auto& k = m_realcolor_tuning.light_key_dir;
    const auto& f = m_realcolor_tuning.light_fill_dir;
    key_dir_world  = Vec3f(k[0], k[1], k[2]);
    fill_dir_world = Vec3f(f[0], f[1], f[2]);

    // 🔑 AQUÍ NO SE NORMALIZA, Y NO ES UN OLVIDO — es lo que hace que el neutro sea bit-idéntico.
    //
    // Lo natural sería normalizar (el shader no renormaliza el NdotL envolvente, así que "vector
    // unitario" es el contrato). Pero la constante `fill` histórica NO ES UNITARIA: su comentario
    // dice "normalized values for (1/1.43, 0.2/1.43, 1/1.43)" y la norma real de (1, 0.2, 1) es
    // 1.42829, no 1.43. El vector mide 0.99767, un 0.23% corto, desde que se escribió. La `key` sí
    // sale unitaria exacta.
    //
    // Ese 0.23% es luz de relleno real que lleva años en la imagen. Normalizar aquí la subiría, y
    // el criterio de esta fase es que con nadie tocando nada el render no cambie NI UN BIT.
    // Así que se respeta el vector tal cual y la normalización se hace donde toca: en el panel,
    // cuando el usuario escribe un ángulo (ahí el vector nace unitario por construcción).
    //
    // Lo único que sí se guarda es el vector nulo: daría NaN en el dot y pintaría el modelo negro.
    if (key_dir_world.squaredNorm()  < 1e-12f) key_dir_world  = Vec3f(0.0f, 0.0f, 1.0f);
    if (fill_dir_world.squaredNorm() < 1e-12f) fill_dir_world = Vec3f(0.0f, 0.0f, 1.0f);
}

GCodeViewer::RealColorFingerprint GCodeViewer::compute_realcolor_fingerprint(int canvas_width, int canvas_height) const
{
    RealColorFingerprint fp;
    const Camera& camera = wxGetApp().plater()->get_camera();
    const auto& view = camera.get_view_matrix().matrix();
    const auto& proj = camera.get_projection_matrix().matrix();
    for (int i = 0; i < 16; ++i) {
        fp.view[i] = static_cast<float>(view.data()[i]);
        fp.proj[i] = static_cast<float>(proj.data()[i]);
    }
    fp.canvas_w = canvas_width;
    fp.canvas_h = canvas_height;
    fp.role_flags = m_extrusions.role_visibility_flags;
    fp.td = m_realcolor_materials.td;
    fp.rgb = m_realcolor_materials.rgb;
    // NEOTKO_REALCOLOR_TAG s251b: sin esto la ventana de materiales parecería rota — ver el
    // comentario del campo en RealColorFingerprint (GCodeViewer.hpp).
    fp.finish = m_realcolor_materials.finish;
    // NEOTKO_PHOTOMODE_TAG s253 (P0): idem para la dirección de las luces — ver el comentario del
    // campo en RealColorFingerprint. Se lee de la MISMA función que alimenta los uniforms
    // (realcolor_light_dirs) para que fingerprint y render no puedan discrepar: si se leyeran por
    // separado de m_realcolor_tuning, el día que Photo Mode los sobreescriba el fingerprint
    // seguiría mirando el valor viejo y la caché no se enteraría.
    {
        Vec3f key_dir, fill_dir;
        realcolor_light_dirs(key_dir, fill_dir);
        fp.light_dirs = { key_dir.x(), key_dir.y(), key_dir.z(), fill_dir.x(), fill_dir.y(), fill_dir.z() };
    }
    fp.layers_z_range[0] = m_layers_z_range[0];
    fp.layers_z_range[1] = m_layers_z_range[1];
    fp.moves_first = static_cast<unsigned int>(m_sequential_view.current.first);
    fp.moves_last = static_cast<unsigned int>(m_sequential_view.current.last);
    return fp;
}

bool GCodeViewer::ensure_realcolor_fbos(int w, int h)
{
    if (w <= 0 || h <= 0)
        return false;

    if (m_realcolor_cache.gl_objects_created() && m_realcolor_cache.tex_w == w && m_realcolor_cache.tex_h == h
        && m_realcolor_fbo_ss == realcolor_supersample())
        return true;
    m_realcolor_fbo_ss = realcolor_supersample();

    // NEOTKO_REALCOLOR_TAG: peel_fbo/accum_fbo are created at REALCOLOR_SUPERSAMPLE x linear
    // resolution (see the constant's comment) — only the final present pass downsamples back
    // to the real canvas size, so `sw`/`sh` are used for every make_attachment() call below,
    // while m_realcolor_cache.tex_w/tex_h keep tracking the BASE canvas size (that's what the
    // cache-hit check above and the fingerprint compare against).
    const int sw = w * realcolor_supersample();
    const int sh = h * realcolor_supersample();
    NEOTKO_LOG(REALCOLOR, "ensure_realcolor_fbos: (re)creating at " << w << "x" << h << " (supersampled " << sw << "x" << sh << ")");
    destroy_realcolor_fbos();

    auto make_attachment = [](GLenum attachment, GLint internal_format, GLenum format, GLenum type, int w, int h) {
        unsigned int tex = 0;
        glsafe(::glGenTextures(1, &tex));
        glsafe(::glBindTexture(GL_TEXTURE_2D, tex));
        glsafe(::glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST));
        glsafe(::glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST));
        glsafe(::glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE));
        glsafe(::glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE));
        glsafe(::glTexImage2D(GL_TEXTURE_2D, 0, internal_format, w, h, 0, format, type, nullptr));
        glsafe(::glFramebufferTexture2D(GL_FRAMEBUFFER, attachment, GL_TEXTURE_2D, tex, 0));
        return tex;
    };

    const GLenum two_draw_bufs[2] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1 };
    // NEOTKO_REALCOLOR_TAG s166 (item 3): peel FBO grows a 3rd target (view-space normal, for
    // SSAO in realcolor_present.fs) — accum FBO stays at 2, it never reads/writes normals.
    // draw-buffer state set here is per-FBO-object in GL and persists across bind/unbind, so
    // the peel loop in render_toolpaths_realcolor() doesn't need its own glDrawBuffers call.
    const GLenum three_draw_bufs[3] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1, GL_COLOR_ATTACHMENT2 };

    for (int i = 0; i < 2; ++i) {
        // peel FBO: color (attach0, RGBA8) + tool/thickness meta (attach1, RGBA32F) +
        // view-space normal (attach2, RGBA32F, s166) + depth-as-texture
        glsafe(::glGenFramebuffers(1, &m_realcolor_cache.peel_fbo[i]));
        glsafe(::glBindFramebuffer(GL_FRAMEBUFFER, m_realcolor_cache.peel_fbo[i]));
        m_realcolor_cache.peel_color_tex[i]  = make_attachment(GL_COLOR_ATTACHMENT0, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, sw, sh);
        m_realcolor_cache.peel_meta_tex[i]   = make_attachment(GL_COLOR_ATTACHMENT1, GL_RGBA32F, GL_RGBA, GL_FLOAT, sw, sh);
        m_realcolor_cache.peel_normal_tex[i] = make_attachment(GL_COLOR_ATTACHMENT2, GL_RGBA32F, GL_RGBA, GL_FLOAT, sw, sh);
        // NEOTKO_REALCOLOR_TAG: GL_DEPTH_COMPONENT24 instead of *32F — 24-bit fixed depth is
        // core since GL1.4 (no GL_ARB_depth_buffer_float dependency), plenty of precision for
        // peel-order comparisons, and keeps the legacy-profile capability list shorter.
        m_realcolor_cache.peel_depth_tex[i] = make_attachment(GL_DEPTH_ATTACHMENT, GL_DEPTH_COMPONENT24, GL_DEPTH_COMPONENT, GL_FLOAT, sw, sh);
        // NEOTKO_REALCOLOR_TAG s166: 3 draw buffers on the peel FBO — UNVERIFIED on real macOS
        // legacy-profile hardware (GL guarantees GL_MAX_DRAW_BUFFERS>=4 since ~GL2.0, but s164
        // already taught us "shouldn't fail" != "doesn't fail" on that profile). If this FBO
        // comes back incomplete on the user's hardware, fall back to reconstructing the normal
        // from screen-space derivatives of v_eye_z directly in realcolor_present.fs instead of
        // this 3rd attachment (drop peel_normal_tex + this glDrawBuffers back to 2).
        glsafe(::glDrawBuffers(3, three_draw_bufs));
        {
            const GLenum status = ::glCheckFramebufferStatus(GL_FRAMEBUFFER);
            if (status != GL_FRAMEBUFFER_COMPLETE) {
                BOOST_LOG_TRIVIAL(error) << "GCodeViewer::ensure_realcolor_fbos: peel_fbo[" << i << "] incomplete";
                NEOTKO_LOG(REALCOLOR, "ensure_realcolor_fbos: peel_fbo[" << i << "] incomplete, status=0x" << std::hex << status << std::dec);
                glsafe(::glBindFramebuffer(GL_FRAMEBUFFER, 0));
                destroy_realcolor_fbos();
                return false;
            }
        }

        // accum FBO: running color (attach0, RGBA16F, LINEAR rgb) + running transmittance (attach1, RGBA16F)
        glsafe(::glGenFramebuffers(1, &m_realcolor_cache.accum_fbo[i]));
        glsafe(::glBindFramebuffer(GL_FRAMEBUFFER, m_realcolor_cache.accum_fbo[i]));
        m_realcolor_cache.accum_color_tex[i]    = make_attachment(GL_COLOR_ATTACHMENT0, GL_RGBA16F, GL_RGBA, GL_FLOAT, sw, sh);
        m_realcolor_cache.accum_transmit_tex[i] = make_attachment(GL_COLOR_ATTACHMENT1, GL_RGBA16F, GL_RGBA, GL_FLOAT, sw, sh);
        glsafe(::glDrawBuffers(2, two_draw_bufs));
        {
            const GLenum status = ::glCheckFramebufferStatus(GL_FRAMEBUFFER);
            if (status != GL_FRAMEBUFFER_COMPLETE) {
                BOOST_LOG_TRIVIAL(error) << "GCodeViewer::ensure_realcolor_fbos: accum_fbo[" << i << "] incomplete";
                NEOTKO_LOG(REALCOLOR, "ensure_realcolor_fbos: accum_fbo[" << i << "] incomplete, status=0x" << std::hex << status << std::dec);
                glsafe(::glBindFramebuffer(GL_FRAMEBUFFER, 0));
                destroy_realcolor_fbos();
                return false;
            }
        }
    }

    // fullscreen NDC quad (GL_TRIANGLE_STRIP, 4 verts), shared by the accum+present passes
    const float quad[8] = { -1.f, -1.f,  1.f, -1.f,  -1.f, 1.f,  1.f, 1.f };
    glsafe(::glGenBuffers(1, &m_realcolor_cache.quad_vbo));
    glsafe(::glBindBuffer(GL_ARRAY_BUFFER, m_realcolor_cache.quad_vbo));
    glsafe(::glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW));
    glsafe(::glBindBuffer(GL_ARRAY_BUFFER, 0));

    glsafe(::glBindFramebuffer(GL_FRAMEBUFFER, 0));
    m_realcolor_cache.tex_w = w;
    m_realcolor_cache.tex_h = h;
    m_realcolor_cache.valid = false; // force a recompute at the new size
    NEOTKO_LOG(REALCOLOR, "ensure_realcolor_fbos: all FBOs complete at " << w << "x" << h);
    return true;
}

void GCodeViewer::destroy_realcolor_fbos()
{
    for (int i = 0; i < 2; ++i) {
        if (m_realcolor_cache.peel_color_tex[i])     glsafe(::glDeleteTextures(1, &m_realcolor_cache.peel_color_tex[i]));
        if (m_realcolor_cache.peel_meta_tex[i])      glsafe(::glDeleteTextures(1, &m_realcolor_cache.peel_meta_tex[i]));
        if (m_realcolor_cache.peel_normal_tex[i])    glsafe(::glDeleteTextures(1, &m_realcolor_cache.peel_normal_tex[i]));
        if (m_realcolor_cache.peel_depth_tex[i])     glsafe(::glDeleteTextures(1, &m_realcolor_cache.peel_depth_tex[i]));
        if (m_realcolor_cache.peel_fbo[i])           glsafe(::glDeleteFramebuffers(1, &m_realcolor_cache.peel_fbo[i]));
        if (m_realcolor_cache.accum_color_tex[i])    glsafe(::glDeleteTextures(1, &m_realcolor_cache.accum_color_tex[i]));
        if (m_realcolor_cache.accum_transmit_tex[i]) glsafe(::glDeleteTextures(1, &m_realcolor_cache.accum_transmit_tex[i]));
        if (m_realcolor_cache.accum_fbo[i])          glsafe(::glDeleteFramebuffers(1, &m_realcolor_cache.accum_fbo[i]));
    }
    if (m_realcolor_cache.quad_vbo)
        glsafe(::glDeleteBuffers(1, &m_realcolor_cache.quad_vbo));
    m_realcolor_cache = RealColorCache{};
}

// NEOTKO_REALCOLOR_TAG s214 (PBR item 3, docs/WIP/REALCOLOR_VIEW/09_HDR_ENVIRONMENT_PLAN.md):
// bakes realcolor_env_sample() into the two flat GL_RGBA8 textures and uploads them. Plain
// glTexImage2D, GL_LINEAR filtering, NO mipmaps (see RealColorEnvCache's comment in
// GCodeViewer.hpp for why GLTexture::load_from_raw_data isn't reused here) — about as
// GL-version-safe as texture creation gets, no MRT/float-texture/FBO capability risk like the
// rest of RealColor had to work around in s163-166. Wrap: GL_REPEAT on S (longitude wraps),
// GL_CLAMP_TO_EDGE on T (poles don't). force_regen=false only (re)creates the GL objects if they
// don't exist yet; force_regen=true also re-bakes pixel content into already-existing textures
// (tuning changed) via glTexSubImage2D, no realloc.
static void realcolor_bake_env_texture(unsigned int& tex, int w, int h, int supersample,
                                        const GCodeViewer::RealColorTuning& tuning, bool create_new)
{
    std::vector<unsigned char> pixels(static_cast<size_t>(w) * h * 4);
    const float inv_ss2 = 1.0f / float(supersample * supersample);
    for (int py = 0; py < h; ++py) {
        for (int px = 0; px < w; ++px) {
            Vec3f accum = Vec3f::Zero();
            for (int sy = 0; sy < supersample; ++sy) {
                for (int sx = 0; sx < supersample; ++sx) {
                    const float u = (px + (sx + 0.5f) / supersample) / float(w);
                    const float v = (py + (sy + 0.5f) / supersample) / float(h);
                    accum += realcolor_env_sample(u, v, tuning);
                }
            }
            accum *= inv_ss2;
            unsigned char* p = &pixels[(static_cast<size_t>(py) * w + px) * 4];
            p[0] = static_cast<unsigned char>(std::clamp(accum.x(), 0.0f, 1.0f) * 255.0f);
            p[1] = static_cast<unsigned char>(std::clamp(accum.y(), 0.0f, 1.0f) * 255.0f);
            p[2] = static_cast<unsigned char>(std::clamp(accum.z(), 0.0f, 1.0f) * 255.0f);
            p[3] = 255;
        }
    }

    if (create_new) {
        glsafe(::glGenTextures(1, &tex));
        glsafe(::glBindTexture(GL_TEXTURE_2D, tex));
        glsafe(::glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR));
        glsafe(::glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR));
        glsafe(::glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT));
        glsafe(::glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE));
        glsafe(::glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data()));
    } else {
        glsafe(::glBindTexture(GL_TEXTURE_2D, tex));
        glsafe(::glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data()));
    }
}

bool GCodeViewer::ensure_realcolor_env_textures(bool force_regen)
{
    const bool create_new = !m_realcolor_env.gl_objects_created();
    if (!create_new && !force_regen)
        return true; // already exists and nothing asked for a re-bake

    NEOTKO_LOG(REALCOLOR, "ensure_realcolor_env_textures: " << (create_new ? "creating" : "re-baking") << " procedural env textures");
    realcolor_bake_env_texture(m_realcolor_env.mirror_tex, REALCOLOR_ENV_MIRROR_W, REALCOLOR_ENV_MIRROR_H,
                                1, m_realcolor_tuning, create_new);
    realcolor_bake_env_texture(m_realcolor_env.irradiance_tex, REALCOLOR_ENV_IRRADIANCE_W, REALCOLOR_ENV_IRRADIANCE_H,
                                REALCOLOR_ENV_IRRADIANCE_SUPERSAMPLE, m_realcolor_tuning, create_new);
    glsafe(::glBindTexture(GL_TEXTURE_2D, 0));
    m_realcolor_env.valid = true;
    return true;
}

// NEOTKO_PHOTOMODE_TAG s242 (F5) ---------------------------------------------------------------
//
// The Photo Mode environment probe. Same technique as RealColor's (s214) — bake a lat-long image
// of the "room" on the CPU, upload it as two plain GL_RGBA8 textures, sample it in the shader —
// but built from the USER'S three lights instead of three fixed studio softboxes, so dragging the
// key light moves its reflection too. That coupling is the whole point: a metal is sold by what it
// reflects, and a reflection that ignores where the light is reads as wrong immediately.
//
// Z is up here, matching the world (bed on XY). realcolor_env_sample() is Y-up because RealColor
// feeds it vectors in its own space — see photo_env_uv() in shells_lit.fs.
static constexpr int PHOTO_ENV_MIRROR_W = 128, PHOTO_ENV_MIRROR_H = 64;
// The irradiance map is tiny ON PURPOSE: every texel is an average over many sub-samples, which
// approximates a diffuse convolution without writing an actual blur pass. Making it bigger would
// cost time and make it *worse* (sharper = less like irradiance).
static constexpr int PHOTO_ENV_IRRADIANCE_W = 16, PHOTO_ENV_IRRADIANCE_H = 8;
static constexpr int PHOTO_ENV_IRRADIANCE_SS = 16;

// One sample of the virtual room, in the direction (u, v) of the equirect map.
static Vec3f photo_env_sample(float u, float v, const PhotoModeState& pm)
{
    const float theta = (u - 0.5f) * 2.0f * float(M_PI);
    const float phi   = (0.5f - v) * float(M_PI);
    const float z = std::sin(phi);
    const float r = std::cos(phi);
    const Vec3f dir(r * std::cos(theta), r * std::sin(theta), z);

    // Ground/sky gradient, the same hemisphere the direct shading uses, so probe and surface agree
    // on where "up" is.
    const float sky_mix = std::clamp(z * 0.5f + 0.5f, 0.0f, 1.0f);
    const float amb = pm.ambient_ground + (pm.ambient_sky - pm.ambient_ground) * sky_mix;
    Vec3f color(amb, amb, amb);

    // One soft disc per enabled light. The angular radius is tied to intensity only loosely: what
    // matters visually is that a brighter light also reads as a bigger source in the reflection.
    const PhotoLight* lights[3] = { &pm.key, &pm.fill, &pm.rim };
    for (const PhotoLight* l : lights) {
        if (!l->enabled || l->intensity <= 0.0f)
            continue;
        const Vec3f ldir = l->dir_world().cast<float>();
        const float cos_angle = dir.dot(ldir);
        // ~14 deg core with a ~6 deg soft edge — a studio softbox, not a point light. A hard-edged
        // disc reflects as a sticker and gives the whole thing away.
        const float cos_r = std::cos(14.0f * float(M_PI) / 180.0f);
        const float w = std::clamp((cos_angle - (cos_r - 0.05f)) / 0.05f, 0.0f, 1.0f);
        const float smooth_w = w * w * (3.0f - 2.0f * w);
        const float gain = smooth_w * l->intensity * 2.0f;
        color += Vec3f(gain * l->tint[0], gain * l->tint[1], gain * l->tint[2]);
    }
    return color;
}

static void photo_bake_env_texture(unsigned int& tex, int w, int h, int supersample,
                                   const PhotoModeState& pm, bool create_new)
{
    std::vector<unsigned char> pixels(static_cast<size_t>(w) * h * 4);
    const float inv_ss2 = 1.0f / float(supersample * supersample);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            Vec3f acc = Vec3f::Zero();
            for (int sy = 0; sy < supersample; ++sy) {
                for (int sx = 0; sx < supersample; ++sx) {
                    const float u = (float(x) + (float(sx) + 0.5f) / float(supersample)) / float(w);
                    const float v = (float(y) + (float(sy) + 0.5f) / float(supersample)) / float(h);
                    acc += photo_env_sample(u, v, pm);
                }
            }
            acc *= inv_ss2;
            unsigned char* p = pixels.data() + 4 * (static_cast<size_t>(y) * w + x);
            for (int c = 0; c < 3; ++c)
                p[c] = (unsigned char)(std::clamp(acc[c], 0.0f, 1.0f) * 255.0f + 0.5f);
            p[3] = 255;
        }
    }

    if (create_new)
        glsafe(::glGenTextures(1, &tex));
    glsafe(::glBindTexture(GL_TEXTURE_2D, tex));
    if (create_new) {
        glsafe(::glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data()));
        glsafe(::glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR));
        glsafe(::glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR));
        // Longitude wraps, latitude does not — the poles must clamp or the sky bleeds into the
        // ground across the seam.
        glsafe(::glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT));
        glsafe(::glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE));
    }
    else
        glsafe(::glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data()));
}

bool GCodeViewer::ensure_photo_env_textures()
{
    const PhotoModeState& pm = photo_mode();

    // Fingerprint: everything photo_env_sample() reads. Comparing this instead of setting a dirty
    // flag from the UI means no code path can forget to invalidate — the bake simply cannot be
    // stale with respect to its own inputs.
    std::array<float, 20> key{};
    int i = 0;
    const PhotoLight* lights[3] = { &pm.key, &pm.fill, &pm.rim };
    for (const PhotoLight* l : lights) {
        key[i++] = l->enabled ? 1.0f : 0.0f;
        key[i++] = l->azimuth_deg;
        key[i++] = l->elevation_deg;
        key[i++] = l->intensity;
        key[i++] = l->tint[0] + 2.0f * l->tint[1] + 4.0f * l->tint[2];
    }
    key[i++] = pm.ambient_ground;
    key[i++] = pm.ambient_sky;

    const bool create_new = !m_photo_env.gl_objects_created();
    if (!create_new && m_photo_env.valid && key == m_photo_env.key)
        return true;

    photo_bake_env_texture(m_photo_env.mirror_tex, PHOTO_ENV_MIRROR_W, PHOTO_ENV_MIRROR_H,
                           1, pm, create_new);
    photo_bake_env_texture(m_photo_env.irradiance_tex, PHOTO_ENV_IRRADIANCE_W, PHOTO_ENV_IRRADIANCE_H,
                           PHOTO_ENV_IRRADIANCE_SS, pm, create_new);
    glsafe(::glBindTexture(GL_TEXTURE_2D, 0));
    m_photo_env.key = key;
    m_photo_env.valid = true;
    return m_photo_env.gl_objects_created();
}

void GCodeViewer::destroy_photo_env_textures()
{
    if (m_photo_env.mirror_tex)     glsafe(::glDeleteTextures(1, &m_photo_env.mirror_tex));
    if (m_photo_env.irradiance_tex) glsafe(::glDeleteTextures(1, &m_photo_env.irradiance_tex));
    m_photo_env = PhotoEnvCache{};
}

void GCodeViewer::destroy_realcolor_env_textures()
{
    if (m_realcolor_env.mirror_tex)     glsafe(::glDeleteTextures(1, &m_realcolor_env.mirror_tex));
    if (m_realcolor_env.irradiance_tex) glsafe(::glDeleteTextures(1, &m_realcolor_env.irradiance_tex));
    m_realcolor_env = RealColorEnvCache{};
}

// NEOTKO_REALCOLOR_TAG: debug-only ImGui panel exposing RealColorTuning (GCodeViewer.hpp) as
// live sliders — same NeoDebug channel (ORCA_DEBUG_REALCOLOR) that already gates NEOTKO_LOG
// calls in this file, so it's zero surface for anyone not already running with that env var.
// Forces a recompute on any change (same m_realcolor_cache.valid=false idiom ensure_realcolor_fbos
// uses on resize) since the peel shader's uniforms only get re-pushed on the next recompute pass.
// NEOTKO_REALCOLOR_TAG s251b (idea A de docs/FUTURE/REALCOLOR_ANISOTROPIC_SHEEN_PLAN.md §5-bis):
// VENTANA DE ACABADO POR FILAMENTO. Se abre desde el botón de la leyenda de la vista RealColor.
//
// 🚨 ESTO NO ES UN PANEL DE DEBUG. Es la primera ventana de RealColor abierta a todo el mundo, y
// por eso NO lleva el gate de NeoDebug::render_panels_enabled() que sí lleva el panel de tuning de
// abajo. La diferencia no es cosmética: el panel de tuning expone los mandos internos del modelo
// óptico (que no están medidos y cuya escala puede cambiar de una sesión a otra), mientras que esto
// expone una pregunta que el usuario sí sabe contestar mirando su bobina — "¿este filamento es
// mate, brillante o silk?".
//
// 🚨 Y NO REBANA, NUNCA. El acabado es puramente visual: no llega al motor por ningún camino (sólo
// alimenta u_finish/u_aniso en realcolor_peel.fs). Eso lo separa del TD, que vive al lado en
// app_config pero SÍ entra al slicer vía neotko_td_mirror, y cuyo editor por eso llama a
// schedule_background_process(). Copiar aquí ese patrón sería relanzar el proceso de fondo por
// mover un slider de brillo. Lo que sí hay que invalidar es el composite de peel — de eso se
// encarga el fingerprint (RealColorFingerprint::finish), no un reslice.
#if NEOTKO_PRIVATE_GUI   // 11-nov-2026 — Lupa y extras de RealColor: carpeta privada
#include "neotko_private/GCodeViewerLupa.inc"
#endif

void GCodeViewer::render_realcolor_materials_panel()
{
    if (!m_realcolor_materials_panel_open)
        return;

    // NEOTKO_REALCOLOR_TAG s253 — PASADA DE PRESENTACIÓN (petición del usuario).
    //
    // El contenido no cambia: cambia cómo se presenta. Lo que había era una lista vertical de 4
    // filamentos, cada uno con su combo y sus cuatro sliders uno debajo de otro, y una pastilla de
    // color de 18 px. Con 4 filamentos ya era una columna larguísima; con 16 (s253) es inmanejable.
    //
    // Tres decisiones, todas del usuario:
    //   · DOS COLUMNAS en vez de una fila por filamento — la mitad de alto y se comparan de un vistazo.
    //   · La pastilla de color al DOBLE (36 px). Es lo que identifica la fila: el usuario dijo
    //     explícitamente que el nombre del filamento le da igual porque el color ya se ve, así que
    //     el color tiene que verse DE VERDAD.
    //   · Tipografía y textos limpios: cabeceras de sección, etiquetas cortas y alineadas, y el
    //     término técnico en el tooltip en vez de en la etiqueta.
    ImGuiWrapper& imgui = *wxGetApp().imgui();
    bool open = true;

    // Ancho fijo, no "lo que salga". Dos tarjetas más los márgenes; la altura sí se deja crecer con
    // el número de filamentos.
    const float card_w = 300.0f;
    ImGui::SetNextWindowSize(ImVec2(card_w * 2.0f + 46.0f, 0.0f), ImGuiCond_FirstUseEver);
    ImGui::Begin(_u8L("Filament finish").c_str(), &open);

    imgui.text_colored(ImVec4(0.62f, 0.62f, 0.62f, 1.0f),
        _u8L("How each filament reflects light and how much light passes through it."));
    imgui.text_colored(ImVec4(0.62f, 0.62f, 0.62f, 1.0f),
        _u8L("Affects the RealColor preview only — it never changes the print."));
    ImGui::Dummy(ImVec2(0.0f, 6.0f));

    // NEOTKO_REALCOLOR_TAG s251e: DOS banderas, no una, y la distinción importa.
    //   `changed`       → hay que recalcular el composite (lo dispara CUALQUIER edición).
    //   `finish_changed`→ además hay que PERSISTIR el acabado en app_config.
    // Con una sola bandera, arrastrar el slider de TD escribiría el acabado a disco en cada frame
    // del arrastre (AppConfig::save() es una escritura de fichero real). El TD tiene su propio
    // camino de guardado explícito más abajo, así que aquí no debe tocar disco.
    bool changed = false;
    bool finish_changed = false;
    const int n_shown = std::clamp(m_realcolor_tool_count, 1, REALCOLOR_MAX_TOOLS);

    // Etiqueta a la izquierda y control a la derecha, con la columna de etiquetas a un ancho fijo.
    // Es lo que hace que las cuatro filas de una tarjeta se lean como una tabla y no como cuatro
    // controles sueltos que empiezan cada uno donde le toca.
    const float label_w = 78.0f;
    auto labelled = [&](const char* text, const char* tip, const std::function<bool()>& widget) {
        // Se guarda la X de ARRANQUE de la fila y el control se coloca en x0 + label_w. Alinear
        // restando el ancho del texto (lo primero que se me ocurrió) deja la columna moviéndose con
        // cada etiqueta, que es justo el desalineado que hace que un panel parezca de programador.
        const float x0 = ImGui::GetCursorPosX();
        imgui.text(text);
        if (tip != nullptr && ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", tip);
        ImGui::SameLine();
        ImGui::SetCursorPosX(x0 + label_w);
        return widget();
    };

    for (int t = 0; t < n_shown; ++t) {
        ImGui::PushID(t);
        // Dos por fila: la segunda se pega a la primera, y a partir de ahí se salta de línea sola.
        if ((t % 2) == 1)
            ImGui::SameLine();
        ImGui::BeginGroup();

        // --- cabecera de la tarjeta: la pastilla grande + el número de slot.
        const ColorRGB& c = m_realcolor_materials.rgb[t];
        ImGui::ColorButton("##swatch", ImVec4(c.r(), c.g(), c.b(), 1.0f),
                           ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoPicker, ImVec2(36, 36));
        ImGui::SameLine();
        ImGui::BeginGroup();
        imgui.text(_u8L("Filament") + " " + std::to_string(t + 1));
        imgui.text_colored(ImVec4(0.55f, 0.55f, 0.55f, 1.0f),
                           realcolor_finish_preset_name(m_realcolor_materials.finish_preset[t]));
        ImGui::EndGroup();

        ImGui::Dummy(ImVec2(0.0f, 2.0f));
        std::array<float, 3>& fin = m_realcolor_materials.finish[t];
        ImGui::PushItemWidth(card_w - label_w - 24.0f);

        // El combo de presets. `Custom` está en la lista para poder MOSTRARLO cuando los sliders no
        // casan con ninguna fila, pero elegirlo a mano no significa nada — por eso seleccionarlo no
        // toca los valores: no hay ningún "valor de Custom" que aplicar.
        const int cur = m_realcolor_materials.finish_preset[t];
        if (labelled(_u8L("Finish").c_str(), _u8L("Starting point. The three sliders below fine-tune it.").c_str(), [&] {
            bool hit = false;
            if (ImGui::BeginCombo("##preset", realcolor_finish_preset_name(cur))) {
                for (int p = 0; p <= (int)RealColorFinishPreset::Silk; ++p) {
                    const bool sel = (p == cur);
                    if (ImGui::Selectable(realcolor_finish_preset_name(p), sel)) {
                        fin = realcolor_finish_preset_values(p);
                        hit = true;
                    }
                    if (sel) ImGui::SetItemDefaultFocus();
                }
                ImGui::EndCombo();
            }
            return hit;
        })) {
            finish_changed = true;
        }

        // Los tres finos, para calibrar contra una foto una vez elegido el preset de partida.
        finish_changed |= labelled(_u8L("Gloss").c_str(),
            _u8L("Strength of the direct highlight.").c_str(),
            [&] { return imgui.slider_float("##gloss", &fin[0], 0.0f, 3.0f, "%.2f"); });
        finish_changed |= labelled(_u8L("Roughness").c_str(),
            _u8L("Higher scatters the reflection; lower keeps it sharp.").c_str(),
            [&] { return imgui.slider_float("##rough", &fin[1], -1.0f, 1.0f, "%.2f"); });
        finish_changed |= labelled(_u8L("Sheen").c_str(),
            _u8L("The silk-like band that runs across the extrusion lines.").c_str(),
            [&] { return imgui.slider_float("##sheen", &fin[2], 0.0f, 3.0f, "%.2f"); });

        // NEOTKO_REALCOLOR_TAG s251e: TD del slot, en la misma tarjeta que su acabado. Están juntos
        // porque son las DOS propiedades ópticas del material — el TD dice cuánta luz atraviesa el
        // plástico y el acabado cómo se refleja en su superficie — y calibrarlas en ventanas
        // distintas obliga a recordar de memoria lo que se acaba de ver.
        //
        // ⚠️ Pero NO se comporta igual, y la UI tiene que decirlo: esto es el único control de esta
        // ventana que acaba tocando la pieza. Por eso el botón de guardar vive abajo y aparte.
        // NEOTKO_REALCOLOR_TAG s253: la etiqueta vuelve a ser "TD" a secas — el usuario pidió el
        // mismo nombre que en el resto del programa. Que esté sin guardar se dice UNA vez, en el
        // botón de abajo, no repetido en cada una de las 16 filas.
        if (labelled(_u8L("TD").c_str(),
                _u8L("Transmission distance, in mm: how deep light travels into this filament.").c_str(),
                [&] { return imgui.slider_float("##td", &m_realcolor_td_edit[t], 0.01f, 10.0f, "%.3f"); })) {
            m_realcolor_td_edit[t] = std::max(0.01f, std::min(10.0f, m_realcolor_td_edit[t]));
            // El preview sí se actualiza al instante — ese es el punto de poder calibrar en vivo.
            // Y basta con tocar m_realcolor_materials.td[]: ya está dentro del fingerprint desde
            // s163, así que el composite se recalcula solo.
            m_realcolor_materials.td[t] = m_realcolor_td_edit[t];   // mm (21-oct-2026)
            m_realcolor_td_dirty = true;
            changed = true;
        }

        ImGui::PopItemWidth();
        ImGui::Dummy(ImVec2(card_w, 4.0f)); // fija el ancho de la tarjeta y deja aire entre filas
        ImGui::EndGroup();
        ImGui::PopID();
    }

    ImGui::Dummy(ImVec2(0.0f, 4.0f));
    ImGui::Separator();
    if (ImGui::Button(_u8L("Reset all to Plastic").c_str())) {
        for (int t = 0; t < REALCOLOR_MAX_TOOLS; ++t)
            m_realcolor_materials.finish[t] = realcolor_finish_preset_values((int)RealColorFinishPreset::Plastic);
        finish_changed = true;
    }

    // NEOTKO_REALCOLOR_TAG s251e: el bloque de guardar del TD. Sólo aparece cuando hay algo sin
    // guardar — un botón permanentemente gris no informa de nada, y uno que aparece SÍ dice "tienes
    // trabajo pendiente" sin tener que leer ningún texto.
    //
    // 🚨 LA ASIMETRÍA QUE ESTA VENTANA TIENE QUE COMUNICAR, y que es la razón de que el usuario
    // pidiera el botón: el acabado (arriba) se guarda solo en cada movimiento porque no sale de la
    // vista previa; el TD NO, porque al guardarlo entra al motor por app_config → neotko_td_mirror →
    // PrintApply y **cambia lo que se imprime**. Guardarlo en cada pixel arrastrado dispararía un
    // reslice por movimiento de ratón. Mientras no se pulse Save, lo que se ve es sólo preview.
    ImGui::Separator();
    if (m_realcolor_td_dirty) {
        imgui.text_colored(ImVec4(1.0f, 0.75f, 0.2f, 1.0f),
            _u8L("TD changed — preview only. Save to apply it to the print (this reslices)."));
        if (ImGui::Button(_u8L("Save TD").c_str())) {
            if (auto* ac = wxGetApp().app_config) {
                char buf[32];
                for (int t = 0; t < REALCOLOR_MAX_TOOLS; ++t) {
                    std::snprintf(buf, sizeof(buf), "%.3f", m_realcolor_td_edit[t]);
                    ac->set("neotko_td_" + std::to_string(t + 1), buf);
                }
                ac->save(); // AppConfig::set() sólo ensucia el store en memoria, ver Tab.cpp
            }
            m_realcolor_td_dirty = false;
            // AHORA sí: el TD es dato de motor, así que hay que reslicear. Es exactamente lo que el
            // editor de TD del diálogo Sandwich hace al confirmar (Tab.cpp), y lo que la ventana de
            // acabado NO hace ni debe hacer.
            if (wxGetApp().plater() != nullptr)
                wxGetApp().plater()->schedule_background_process();
            NEOTKO_LOG(REALCOLOR, "render_realcolor_materials_panel: TD saved -> app_config + reslice");
        }
        ImGui::SameLine();
        if (ImGui::Button(_u8L("Discard").c_str())) {
            // Recarga SÓLO el TD desde app_config, que es la fuente de verdad. Deliberadamente no
            // se llama a refresh_realcolor_materials(): esa función además re-deriva los colores
            // desde la lista de filamentos, que aquí no tenemos a mano y que además no ha cambiado.
            // Descartar una edición de TD tiene que revertir el TD y nada más.
            auto* ac = wxGetApp().app_config;
            for (int t = 0; t < REALCOLOR_MAX_TOOLS; ++t) {
                float td = 1.0f;
                if (ac) {
                    const std::string v = ac->get("neotko_td_" + std::to_string(t + 1));
                    try { if (!v.empty()) td = std::stof(v); } catch (...) {}
                }
                td = std::max(0.01f, std::min(10.0f, td));
                m_realcolor_td_edit[t] = td;
                m_realcolor_materials.td[t] = td;   // mm (21-oct-2026)
            }
            m_realcolor_td_dirty = false;
            changed = true;
            NEOTKO_LOG(REALCOLOR, "render_realcolor_materials_panel: TD edit discarded, reloaded from app_config");
        }
    }

    ImGui::End();
    if (!open)
        m_realcolor_materials_panel_open = false;

    if (finish_changed) {
        // La etiqueta del combo se RECALCULA desde los valores, no se guarda: mover un slider a
        // mano tiene que hacer que ponga "Custom" solo, sin que nadie lo escriba en ningún sitio.
        // Ver realcolor_finish_match_preset().
        if (auto* ac = wxGetApp().app_config) {
            char buf[64];
            for (int t = 0; t < REALCOLOR_MAX_TOOLS; ++t) {
                const std::array<float, 3>& f = m_realcolor_materials.finish[t];
                std::snprintf(buf, sizeof(buf), "%.3f,%.3f,%.3f", f[0], f[1], f[2]);
                ac->set("neotko_finish_" + std::to_string(t + 1), buf);
            }
            // AppConfig::set() sólo marca el store en memoria como sucio, nunca escribe a disco —
            // misma razón por la que el editor de TD del diálogo Sandwich llama a save() al
            // confirmar (ver Tab.cpp). Sin esto el ajuste sólo sobreviviría a un cierre limpio.
            ac->save();
        }
        for (int t = 0; t < REALCOLOR_MAX_TOOLS; ++t)
            m_realcolor_materials.finish_preset[t] = realcolor_finish_match_preset(m_realcolor_materials.finish[t]);
        NEOTKO_LOG(REALCOLOR, "render_realcolor_materials_panel: finish changed -> app_config");
    }

    // Invalidar el composite cacheado ante CUALQUIER edición (acabado o TD). El fingerprint ya lo
    // detectaría por su cuenta —ambos campos están dentro—, pero hacerlo explícito evita depender de
    // que alguien recuerde mantener ese struct al día al añadir el siguiente mando.
    if (changed || finish_changed)
        m_realcolor_cache.valid = false;
}

// NEOTKO_PHOTOMODE_TAG s253 — EL PANEL DEL MODO FOTO EN EL VISOR DE GCODE.
//
// Panel de USUARIO, no de debug: no lleva el gate de NeoDebug::render_panels_enabled(). Existe sólo
// mientras el modo está encendido Y es de esta pestaña, así que no puede aparecer donde no toca.
//
// Vive aparte del "RealColor Tuning" por la razón que el usuario dio en s253 y que conviene no
// perder: aquel panel es la **verdad del color** (valores calibrados y congelados para que la
// predicción de color sea fiable), éste es el **aspecto**. Mezclarlos invita a descalibrar la
// simulación mientras uno cree estar colocando una luz para una foto.
//
// De momento sólo la dirección de las dos luces. La intensidad NO está, a propósito — ver
// realcolor_light_dirs() para el porqué (es la misma frontera).
// NEOTKO_PHOTOMODE_TAG s253 — PRUEBA INSTRUMENTADA DEL CAMINO DE EXPORT.
//
// El usuario pidió explícitamente instrumentar este camino ANTES de escribirlo, porque el export de
// Photo Mode ya se aparcó tras 4-5 intentos fallidos. Esta función es esa instrumentación, y se
// dispara con un botón porque el canal REALCOLOR lleva mucho tráfico de render normal: sin un
// disparador y un bloque delimitado, el dato útil se pierde entre el ruido.
//
// NO escribe ninguna imagen. Reserva a tamaño de fichero, mide, y lo deja todo como estaba. Los
// tres modos de fallo de este camino se ven IDÉNTICOS una vez hay un PNG de por medio ("la foto
// salió rara"), y aquí se distinguen antes de que exista el PNG.
// NEOTKO_PHOTOMODE_TAG s253 — ver la declaración en el .hpp.
void GCodeViewer::render_realcolor_for_export(int w, int h, int screen_ref_h)
{
    // RAII a mano: si render_toolpaths_realcolor() saliera por cualquiera de sus retornos tempranos
    // (shaders ausentes, FBOs fallidos) la bandera tiene que bajar igual. Dejarla armada dejaría la
    // PANTALLA renderizando sin paneles, sin supersampling y sin la guarda de cámara en movimiento
    // — un modo fantasma imposible de diagnosticar porque nada lo anuncia.
    struct Guard {
        GCodeViewer* v;
        ~Guard() { v->m_realcolor_export = false; v->m_realcolor_export_ref_h = 0; }
    } guard{ this };

    m_realcolor_export       = true;
    m_realcolor_export_ref_h = screen_ref_h;

    // 🔑 s253c: el supersampling se decide AQUÍ, una vez, y se guarda — ver realcolor_supersample().
    // Se mantiene el ×2 siempre que quepa, porque es lo que difumina las juntas entre cordones; sin
    // él la foto sale llena de puntitos del fondo. Sólo se cae a 1 cuando el tamaño interno no cabe.
    //
    // El presupuesto sale MEDIDO, no estimado: la pantalla del usuario ya sostiene 13.6 Mpx de
    // buffers de peel. 16 Mpx deja margen y cubre 1080p y 1440p con ×2; 4K se queda en ×1, donde el
    // píxel es tan pequeño que las juntas pesan mucho menos de todas formas.
    const double internal_mpx = (double)w * 2.0 * (double)h * 2.0 / 1.0e6;
    m_realcolor_export_ss = (internal_mpx <= 16.0) ? 2 : 1;
    NEOTKO_LOG(REALCOLOR, "photo_export: ss_peel=" << m_realcolor_export_ss
               << " (interno " << (w * m_realcolor_export_ss) << "x" << (h * m_realcolor_export_ss)
               << " = " << (double)w * m_realcolor_export_ss * (double)h * m_realcolor_export_ss / 1.0e6
               << " Mpx, presupuesto 16 Mpx)"
               << (m_realcolor_export_ss == 1 ? "  <- SIN promediado: las juntas entre cordones saldran marcadas" : ""));

    // El fingerprint lleva canvas_w/h dentro, así que este tamaño distinto ya fuerza el recompute
    // por su cuenta. Se invalida igualmente y a propósito: depender de que un struct de 8 campos
    // esté al día es justo lo que falló en s251b con `finish`.
    m_realcolor_cache.valid = false;

    const auto t0 = std::chrono::steady_clock::now();
    render_toolpaths_realcolor(w, h);
    const auto t1 = std::chrono::steady_clock::now();
    NEOTKO_LOG(REALCOLOR, "photo_export: render " << w << "x" << h << " en "
               << std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count() << " ms");
}

void GCodeViewer::realcolor_export_probe(int req_w, int req_h)
{
    GLCanvas3D* canvas = wxGetApp().plater()->get_current_canvas3D();
    const int screen_h = (canvas != nullptr) ? canvas->get_canvas_size().get_height() : 0;
    const int screen_w = (canvas != nullptr) ? canvas->get_canvas_size().get_width()  : 0;

    GLint max_tex = 0, max_rb = 0;
    glsafe(::glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max_tex));
    glsafe(::glGetIntegerv(GL_MAX_RENDERBUFFER_SIZE, &max_rb));

    NEOTKO_LOG(REALCOLOR, "================ photo_export PROBE ================");
    NEOTKO_LOG(REALCOLOR, "photo_export: canvas=" << screen_w << "x" << screen_h
               << "  pedido=" << req_w << "x" << req_h
               << "  gl_max_tex=" << max_tex << " gl_max_rb=" << max_rb);

    // --- 1. lo que costaría, ANTES de intentarlo -----------------------------------------------
    //
    // El límite de textura NO es la restricción que muerde: en Apple Silicon suele ser 16384, así
    // que una petición imposible por memoria PASA la comprobación de tamaño y el fallo se traslada
    // a la reserva, donde puede no dar error y simplemente irse a memoria del sistema (lentísimo).
    // Por eso se estima el coste explícitamente y se registra.
    const int    ss   = m_realcolor_export ? 1 : realcolor_supersample(); // el probe mide el caso export
    const double px   = (double)req_w * ss * (double)req_h * ss;
    // 2 slots de: color RGBA8(4) + meta RGBA32F(16) + normal RGBA32F(16) + depth 32F(4)
    //           + accum color RGBA8(4) + accum transmit RGBA32F(16)  =  2 * 60 B/px
    const double mb   = px * 2.0 * 60.0 / (1024.0 * 1024.0);
    NEOTKO_LOG(REALCOLOR, "photo_export: ss_peel(export)=" << ss
               << "  interno=" << (req_w * ss) << "x" << (req_h * ss)
               << "  vram_estimada=" << (long)mb << "MB");
    if (max_tex > 0 && (req_w * ss > max_tex || req_h * ss > max_tex))
        NEOTKO_LOG(REALCOLOR, "photo_export: ⚠️ el tamaño interno SUPERA GL_MAX_TEXTURE_SIZE — habría que recortar");

    // --- 2. ¿se puede reservar de verdad? ------------------------------------------------------
    const auto t0 = std::chrono::steady_clock::now();
    const bool fbos_ok = ensure_realcolor_fbos(req_w, req_h);
    const auto t1 = std::chrono::steady_clock::now();
    NEOTKO_LOG(REALCOLOR, "photo_export: ensure_realcolor_fbos(" << req_w << "x" << req_h << ") -> "
               << (fbos_ok ? "OK" : "FALLÓ")
               << "  (" << std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count() << " ms)"
               << (fbos_ok ? "" : "  <- con esto, el export saldría por el camino PLANO"));

    // --- 3. el estado que dispararía las otras dos trampas -------------------------------------
    const bool moving = (canvas != nullptr) && canvas->is_camera_moving();
    NEOTKO_LOG(REALCOLOR, "photo_export: camera_moving=" << (moving ? 1 : 0)
               << (moving ? "  <- se IGNORA durante el export (si no, foto plana sin aviso)" : ""));

    const float scale = (screen_h > 0) ? (float)req_h / (float)screen_h : 1.0f;
    NEOTKO_LOG(REALCOLOR, "photo_export: escala_pantalla=" << scale
               << "  ao_radius " << REALCOLOR_AO_RADIUS_PX << "->" << (REALCOLOR_AO_RADIUS_PX * scale)
               << "  sss_radius " << m_realcolor_tuning.sss_radius_px
               << "->" << (m_realcolor_tuning.sss_radius_px * scale));

    NEOTKO_LOG(REALCOLOR, "photo_export: shells=" << m_shells.volumes.volumes.size()
               << "  tools=" << m_realcolor_tool_count
               << "  n_max_peel se recalcula por frame (ver 'peel budget' arriba)");

    // --- 4. dejarlo TODO como estaba -----------------------------------------------------------
    //
    // Restaurar el tamaño de pantalla no es cortesía: ensure_realcolor_fbos destruye y recrea al
    // cambiar de tamaño, así que salir de aquí con los FBOs a tamaño de fichero dejaría la pantalla
    // renderizando a resolución de foto hasta el siguiente cambio de tamaño de ventana.
    if (screen_w > 0 && screen_h > 0)
        ensure_realcolor_fbos(screen_w, screen_h);
    m_realcolor_cache.valid = false; // el composite cacheado es de otro tamaño: hay que rehacerlo
    NEOTKO_LOG(REALCOLOR, "photo_export: restaurado a " << screen_w << "x" << screen_h);
    NEOTKO_LOG(REALCOLOR, "================ fin PROBE ================");
}

void GCodeViewer::render_photo_panel_realcolor()
{
    PhotoModeState& pm = photo_mode();
    if (!pm.active || pm.owner != PhotoOwner::Preview)
        return;

    // NEOTKO_REALCOLOR_TAG s253 — PASADA DE PRESENTACIÓN.
    //
    // Lo que había eran cuatro sliders de grados, que es exactamente la forma equivocada de apuntar
    // una luz: obliga a resolver una dirección componente a componente mirando la escena. Ahora son
    // dos BOLAS arrastrables, la misma que ya usa el modo foto de la pestaña de preparación —
    // literalmente la misma función, no una copia (se mudó a PhotoMode.cpp en s253 para esto).
    //
    // Los grados siguen ahí, debajo y en gris: sirven para anotar un ajuste y reproducirlo, que es
    // lo único que un número hace mejor que un gesto.
    ImGuiWrapper& imgui = *wxGetApp().imgui();
    const float ball_px = 108.0f;
    const float col_w   = ball_px + 16.0f;
    ImGui::SetNextWindowSize(ImVec2(col_w * 2.0f + 32.0f, 0.0f), ImGuiCond_FirstUseEver);
    ImGui::Begin(_u8L("Photo mode").c_str());

    imgui.text_colored(ImVec4(0.62f, 0.62f, 0.62f, 1.0f),
        _u8L("Drag a light to aim it. The centre is straight overhead, the rim is the horizon."));
    ImGui::Dummy(ImVec2(0.0f, 6.0f));

    bool changed = false;

    // Una columna por luz: título, bola, y los grados debajo. Las dos del mismo ancho para que la
    // ventana se lea como un par y no como dos cosas apiladas por casualidad.
    auto light_column = [&](const char* title, PhotoLight& light) {
        ImGui::BeginGroup();
        imgui.text(title);
        ImGui::Dummy(ImVec2(0.0f, 2.0f));
        if (photo_light_ball(title, light, ball_px))
            changed = true;
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%.0f\xc2\xb0 / %.0f\xc2\xb0", light.azimuth_deg, light.elevation_deg);
        imgui.text_colored(ImVec4(0.55f, 0.55f, 0.55f, 1.0f), buf);
        ImGui::Dummy(ImVec2(col_w, 0.0f));
        ImGui::EndGroup();
    };

    light_column(_u8L("Key light").c_str(), pm.key);
    ImGui::SameLine();
    light_column(_u8L("Fill light").c_str(), pm.fill);

    ImGui::Dummy(ImVec2(0.0f, 8.0f));
    ImGui::Separator();
    ImGui::Dummy(ImVec2(0.0f, 4.0f));

    if (ImGui::Button(_u8L("Reset lights").c_str(), ImVec2(col_w - 8.0f, 0.0f))) {
        // Vuelve a las direcciones calibradas de RealColor, no a las de PhotoLight: dentro de esta
        // vista "lo normal" es lo que RealColor usa cuando el modo está apagado, no lo que usa
        // Prepare. Un reset que te deja en un sitio distinto del que tenías antes de entrar sería
        // un reset que no resetea.
        //
        // Leído del tuning a propósito, no de las constantes literales: si algún día se recalibra
        // RealColor, el reset tiene que ir a la calibración vigente.
        const auto& kt = m_realcolor_tuning.light_key_dir;
        const auto& ft = m_realcolor_tuning.light_fill_dir;
        pm.key.set_from_dir_world(Vec3d(kt[0], kt[1], kt[2]));
        pm.fill.set_from_dir_world(Vec3d(ft[0], ft[1], ft[2]));
        changed = true;
    }
    ImGui::SameLine();
    if (ImGui::Button(_u8L("Exit photo mode").c_str(), ImVec2(col_w - 8.0f, 0.0f)))
        wxGetApp().plater()->set_photo_mode(false);

    // --- export (en construcción) --------------------------------------------------------------
    ImGui::Dummy(ImVec2(0.0f, 6.0f));
    ImGui::Separator();
    ImGui::Dummy(ImVec2(0.0f, 4.0f));
    imgui.text_colored(ImVec4(0.62f, 0.62f, 0.62f, 1.0f), _u8L("Image export"));
    ImGui::PushItemWidth(col_w);
    ImGui::Combo("##res", &m_realcolor_export_res,
                 "1920 x 1080\0" "2560 x 1440\0" "3840 x 2160\0\0");
    ImGui::PopItemWidth();
    ImGui::Checkbox(_u8L("Transparent background").c_str(), &pm.transparent_bg);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", _u8L("Off: pure white. On: the background stays transparent in the PNG.").c_str());

    // La resolución elegida viaja a PhotoModeState, que es de donde la lee photo_grab().
    {
        static const int s_res[3][2] = { { 1920, 1080 }, { 2560, 1440 }, { 3840, 2160 } };
        const int idx = std::clamp(m_realcolor_export_res, 0, 2);
        pm.export_w = s_res[idx][0];
        pm.export_h = s_res[idx][1];
        // 🔑 SUPERSAMPLING DE FOTO A 1, SIEMPRE, en este camino. El del peel ya hace ese trabajo y
        // apilarlos multiplica la memoria por 4 sobre unas texturas RGBA32F — son gigabytes. Ver
        // §10.2 del plan. No es un mando que el usuario deba poder subir aquí.
        pm.export_ss = 1;
    }

    if (ImGui::Button(_u8L("Save PNG...").c_str(), ImVec2(col_w - 8.0f, 0.0f))) {
        static const int s_res[3][2] = { { 1920, 1080 }, { 2560, 1440 }, { 3840, 2160 } };
        const int idx = std::clamp(m_realcolor_export_res, 0, 2);
        // La medición se dispara SIEMPRE junto al guardado, no en un botón aparte: así el log de un
        // export fallido está al lado del intento que falló, que es lo que el usuario pidió. Cuesta
        // una reserva de FBO extra por foto y ahorra una compilación por hipótesis.
        realcolor_export_probe(s_res[idx][0], s_res[idx][1]);
        if (GLCanvas3D* cv = wxGetApp().plater()->get_preview_canvas3D())
            cv->photo_export_save_png();
    }
    ImGui::SameLine();
    if (ImGui::Button(_u8L("Copy image").c_str(), ImVec2(col_w - 8.0f, 0.0f))) {
        if (GLCanvas3D* cv = wxGetApp().plater()->get_preview_canvas3D())
            cv->photo_export_to_clipboard();
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", _u8L("Copies the picture straight to the clipboard, ready to paste into an email.").c_str());

    ImGui::End();

    // Mismo motivo que en la ventana de materiales (s251b): el composite de RealColor está cacheado
    // y sin esto la luz se movería en el panel pero no en pantalla hasta orbitar la cámara. El
    // fingerprint ya lo detectaría por su cuenta —las direcciones están dentro desde s253— pero
    // hacerlo explícito evita depender de que alguien mantenga ese struct al día.
    if (changed)
        m_realcolor_cache.valid = false;
}

void GCodeViewer::render_realcolor_debug_panel()
{
    // NEOTKO_SMOOTHNORMALS_TAG s229: moved off the REALCOLOR log channel onto the shared panel
    // gate, so ORCA_DEBUG_RENDER=1 opens this and the Shading panel together and ORCA_DEBUG_ALL
    // no longer drops floating windows on anyone capturing logs. ORCA_DEBUG_REALCOLOR keeps doing
    // what it always did for the NEOTKO_LOG calls in this file.
    if (!NeoDebug::render_panels_enabled())
        return;

    ImGuiWrapper& imgui = *wxGetApp().imgui();
    ImGui::Begin("RealColor Tuning");
    bool changed = false;
    changed |= ImGui::Checkbox("medio KM por canal (7-nov)", &m_realcolor_tuning.km_medium);
    changed |= imgui.slider_float("KM fuerza", &m_realcolor_tuning.km_force, 0.2f, 6.0f, "%.2f");
    changed |= imgui.slider_float("accum seed gray", &m_realcolor_tuning.accum_seed_gray, 0.0f, 1.0f);
    // NEOTKO_REALCOLOR_TAG s251c: LA LUZ DIRECTA. Hasta hoy vivía en #define y no se podía tocar —
    // ver el diagnóstico en 140/realcolor_peel.vs. Va LO PRIMERO del panel a propósito: es el
    // término dominante de la imagen (la difusa llega a 0.66 frente a 0.075 del especular), o sea
    // lo primero que hay que mirar cuando algo "no se puede bajar".
    //
    // 🔑 "luz envolvente" es el mando que de verdad ataca la veta de los cordones. Los otros cuatro
    // sólo cambian CUÁNTA luz hay; éste cambia CÓMO cae. Un cilindro con Lambert puro tiene la
    // generatriz iluminada 3.14 veces más brillante que su propia media, y eso no se arregla
    // bajando la intensidad — sólo oscureciendo la escena entera.
    //
    // Neutro exacto (imagen pre-s251c) = 0.48 · 0.18 · 0.075 · 20 · 0.00.
    ImGui::Separator();
    // ⚠️ s251d: RANGOS ENSANCHADOS Y CON NEGATIVOS a petición del usuario, para poder pasarse de
    // frenada a propósito mientras se caza el residuo de luz. Un valor negativo aquí NO es física:
    // es RESTAR el término, y sirve para ver qué desaparece. No calibrar en negativo.
    changed |= imgui.slider_float("luz principal (difusa)", &m_realcolor_tuning.light_key, -2.0f, 3.0f, "%.3f");
    changed |= imgui.slider_float("luz relleno (difusa)", &m_realcolor_tuning.light_fill, -2.0f, 3.0f, "%.3f");
    changed |= imgui.slider_float("luz especular", &m_realcolor_tuning.light_spec, -1.0f, 1.0f, "%.3f");
    changed |= imgui.slider_float("luz nitidez especular", &m_realcolor_tuning.light_shininess, 1.0f, 200.0f, "%.0f");
    changed |= imgui.slider_float("luz envolvente (wrap)", &m_realcolor_tuning.light_wrap, 0.0f, 1.0f, "%.2f");

    // NEOTKO_PHOTOMODE_TAG s253 — LA DIRECCIÓN DE LAS LUCES NO VIVE AQUÍ, Y ES A PROPÓSITO.
    //
    // Estuvo en este panel durante media sesión y el usuario lo cortó con un argumento que vale la
    // pena dejar escrito, porque es una frontera de diseño y no una preferencia de sitio:
    //
    //   **este panel es la VERDAD DEL COLOR, no el aspecto.** Lo que hay aquí son valores
    //   calibrados y luego congelados para que RealColor prediga bien el color impreso. Un mando
    //   cosmético —mover la luz para que la foto quede bonita— metido entre ellos invita a
    //   descalibrar la simulación sin querer, y encima el panel ya está desbordado.
    //
    // Así que la dirección de las luces vive en el panel del MODO FOTO
    // (render_photo_panel_realcolor()), que es de usuario y no de debug, y sólo existe mientras el
    // modo está encendido. Fuera del modo, RealColor usa sus direcciones calibradas de siempre y
    // nadie puede moverlas por accidente.
    // NEOTKO_REALCOLOR_TAG s251d: EL AISLADOR. Esto es la herramienta de diagnóstico de verdad —
    // los rangos negativos de arriba te dicen que algo baja, esto te dice QUÉ es.
    //   0 normal · 1 difusa direccional · 2 ambiente · 3 especular · 4 rim · 5 aniso · 6 color base
    //   7 NEGRO ← el más importante: si aún se ve algo, NO viene del peel.
    changed |= ImGui::SliderInt("SOLO termino (0=off,7=negro)", &m_realcolor_tuning.light_solo, 0, 7);
    ImGui::Separator();
    changed |= imgui.slider_float("ambient ground", &m_realcolor_tuning.ambient_ground, 0.0f, 1.0f);
    changed |= imgui.slider_float("ambient sky", &m_realcolor_tuning.ambient_sky, 0.0f, 1.0f);
    changed |= imgui.slider_float("fresnel power", &m_realcolor_tuning.fresnel_power, 0.5f, 10.0f);
    changed |= imgui.slider_float("fresnel strength", &m_realcolor_tuning.fresnel_strength, 0.0f, 1.0f);
    // NEOTKO_REALCOLOR_TAG: global TD multiplier — manual override + cheap visual calibration,
    // see the set_uniform call in the accum pass above (RealColorTuning.td_scale).
    changed |= imgui.slider_float("TD scale", &m_realcolor_tuning.td_scale, 0.1f, 3.0f, "%.2f");

    // NEOTKO_REALCOLOR_TAG s214 (PBR item 1/3, 08_PBR_IBL_SSS_PLAN.md / 09_HDR_ENVIRONMENT_PLAN.md):
    // ambient_ground/sky above + these 3 tints now BAKE the procedural env textures (item 3)
    // instead of feeding realcolor_peel.vs directly (item 1, superseded) — see
    // realcolor_env_sample() in this file. No ColorEdit3 wrapper in ImGuiWrapper — this file
    // already mixes imgui.slider_float with raw ImGui::DragInt/TextColored calls elsewhere (see
    // render_expert_gcode_reprocessor_panel above), same pattern here.
    ImGui::Separator();
    ImGui::TextUnformatted("PBR (env texture tints, item 2: subsurface scattering)");
    changed |= ImGui::ColorEdit3("ambient ground tint", m_realcolor_tuning.ambient_ground_tint.data());
    changed |= ImGui::ColorEdit3("ambient sky tint", m_realcolor_tuning.ambient_sky_tint.data());
    changed |= ImGui::ColorEdit3("fresnel/rim tint", m_realcolor_tuning.fresnel_tint.data());
    // NEOTKO_REALCOLOR_TAG s214 (PBR item 2): see compute_sss() in realcolor_present.fs.
    changed |= imgui.slider_float("SSS strength", &m_realcolor_tuning.sss_strength, 0.0f, 1.0f);
    changed |= imgui.slider_float("SSS radius (px)", &m_realcolor_tuning.sss_radius_px, 0.0f, 24.0f);
    changed |= imgui.slider_float("SSS reference TD (mm)", &m_realcolor_tuning.sss_reference_td, 0.05f, 5.0f);

    // NEOTKO_REALCOLOR_TAG s243: los tres frentes de esta sesión, todos con un neutro explícito
    // (0 / 0 / 1-1) que devuelve la imagen a pre-s243 sin recompilar — para poder A/B cada uno por
    // separado contra una foto, que es como se calibró td_scale en su día.
    ImGui::Separator();
    ImGui::TextUnformatted("s243: huecos (F1), acabado (F4), grade (F5)");
    // F1 (s243b): dos sliders, no uno. El lateral es el que cierra los huecos que se ven y llega
    // hasta 0.25mm; el vertical NO cierra huecos (sólo funde capas) y por eso su tope es 10x más
    // bajo — pasarse ahí borra la costura entre capas y descuadra el bias del peel, que se acota
    // con la altura real del path. Ver realcolor_peel.vs.
    // s243d: topes subidos (0.25→0.50 y 0.025→0.05) porque los defaults nuevos son justo los
    // valores que el usuario eligió, y ambos estaban CLAVADOS en el tope anterior. Un slider cuyo
    // default es su máximo no permite explorar hacia arriba, y todavía quedan huecos por cerrar.
    // ⚠️ Regla para el vertical: mantenerlo por debajo de ~1/4 de la altura de capa más fina de la
    // escena. Por encima de eso el engorde en Z se acerca al `bias_cap` del peel (que vale media
    // altura REAL del path, realcolor_peel.fs) y la comparación de profundidad empieza a medir
    // contra una geometría que no existe — el fallo que arregló s166.
    changed |= imgui.slider_float("swell flancos (mm)", &m_realcolor_tuning.swell_lateral_mm, 0.0f, 0.50f, "%.3f");
    changed |= imgui.slider_float("swell vertical (mm)", &m_realcolor_tuning.swell_vertical_mm, 0.0f, 0.05f, "%.3f");
    // NEOTKO_REALCOLOR_TAG s249 (vías 1+2, docs/FUTURE/REALCOLOR_SWELL_WITHOUT_EXPANSION_PLAN.md):
    // las tres perillas nuevas, todas con neutro explícito (k=0, k=0, silueta=1) que devuelve la
    // imagen a la de s243 sin recompilar. Conviven con los dos sliders absolutos de arriba a
    // propósito: el A/B es el punto, no sustituir el look que el usuario ya calibró.
    //
    // Equivalencias para calibrar sin ir a ciegas, sobre un cordón típico de 0.42 mm de ancho:
    // el default absoluto de 0.500 mm equivale a k ≈ 1.19. O sea que para probar "lo mismo pero
    // proporcional" hay que bajar el absoluto a 0 y subir la k hasta ~1.2; el criterio de éxito
    // del plan es que a la MITAD de eso (k ≈ 0.6) los huecos sigan cerrados — si eso pasa, la
    // expansión desaparece sola y no hace falta nada más.
    //
    // ⚠️ El tope del vertical es 0.25 A PROPÓSITO, no por estética: es la regla de s243 ("el
    // hinchado en Z por debajo de ~1/4 de la altura de capa") convertida en el máximo del slider.
    // Como aquí la fracción se aplica sobre la altura del PROPIO path, el slider ya no se puede
    // llevar al terreno donde el bias del peel mide contra geometría inexistente (fallo de s166),
    // ni siquiera en una escena con capas de alturas mezcladas por ALH.
    changed |= imgui.slider_float("swell flancos x ancho (k)", &m_realcolor_tuning.swell_lateral_k, 0.0f, 1.5f, "%.3f");
    changed |= imgui.slider_float("swell vertical x altura (k)", &m_realcolor_tuning.swell_vertical_k, 0.0f, 0.25f, "%.3f");
    // Vía 2: 1.0 = la silueta se hincha como siempre, 0.0 = el perímetro externo (y el de voladizo)
    // no se hincha nada de lado y el contorno de la pieza se queda exactamente donde dice el gcode.
    changed |= imgui.slider_float("swell silueta (perim. ext.)", &m_realcolor_tuning.swell_external_scale, 0.0f, 1.0f, "%.2f");
    changed |= imgui.slider_float("surface finish", &m_realcolor_tuning.finish_strength, 0.0f, 1.0f);
    changed |= imgui.slider_float("grade contrast", &m_realcolor_tuning.grade_contrast, 0.5f, 1.5f, "%.2f");
    changed |= imgui.slider_float("grade saturation", &m_realcolor_tuning.grade_saturation, 0.0f, 1.5f, "%.2f");
    // F6: a 0 se ve exactamente el problema que resuelve (el fondo colándose por el cuerpo de la
    // pieza), lo cual lo convierte en su propio A/B.
    changed |= imgui.slider_float("silueta opaca", &m_realcolor_tuning.fill_interior, 0.0f, 1.0f, "%.2f");
    // NEOTKO_REALCOLOR_TAG s251 (Fase 0 del brillo anisótropo). Cómo probarlo, en orden:
    //
    //  1) "aniso DEBUG" a 1 PRIMERO, antes de tocar el brillo. Es la MEDIDA, no el efecto. Sobre un
    //     top planchado el color tiene que salir plano y uniforme (todas las scanlines comparten
    //     eje) y cambiar de matiz si cambias el ángulo de relleno. Un perímetro externo tiene que
    //     salir GRIS: es un bucle cerrado, no tiene eje dominante, confianza 0. Si eso no se
    //     cumple, el dato está mal y no merece la pena mirar el brillo siquiera.
    //  2) Luego DEBUG a 0 y subir "aniso fuerza". El sitio donde mirar es un top de cerca, con la
    //     cámara orbitando: el brillo tiene que BARRER a lo ancho de los cordones, no seguir a la
    //     cámara como una mancha redonda. En una pared vertical también se ve (ahí el eje sale de
    //     la normal, sin depender del dato de arriba).
    //  3) "aniso nitidez" alto = franja fina y metálica; bajo = satinado ancho.
    //
    // El tope de fuerza es 2.0 y no 1.0 a propósito: es un término nuevo, todavía no sabemos a qué
    // escala vive, y la lección de s249 dice que un default clavado en el máximo de su slider no es
    // un óptimo sino un mando mal parametrizado. Mejor que sobre recorrido y no que falte.
    ImGui::Separator();
    changed |= imgui.slider_float("aniso fuerza", &m_realcolor_tuning.aniso_strength, 0.0f, 2.0f, "%.3f");
    changed |= imgui.slider_float("aniso nitidez", &m_realcolor_tuning.aniso_sharpness, 2.0f, 200.0f, "%.0f");
    changed |= imgui.slider_float("aniso confianza min", &m_realcolor_tuning.aniso_min_conf, 0.0f, 1.0f, "%.2f");
    changed |= imgui.slider_float("aniso DEBUG (eje)", &m_realcolor_tuning.aniso_debug, 0.0f, 1.0f, "%.2f");
    ImGui::End();
    if (changed) {
        m_realcolor_cache.valid = false;
        // NEOTKO_REALCOLOR_TAG s214 (PBR item 3): also re-bake the env textures — cheap (a few
        // thousand realcolor_env_sample() calls on the CPU, see ensure_realcolor_env_textures),
        // simplest to just always invalidate rather than track which specific sliders feed the
        // generator vs. the shader directly.
        m_realcolor_env.valid = false;
        NEOTKO_LOG(REALCOLOR, "render_realcolor_debug_panel: tuning changed, forcing recompute");
    }
}

// NEOTKO_GCODE_REPROCESSOR — PRO-only rule editor. Gated on app_config "neotko_libre_mode"
// (real user feature, not a NeoDebug channel — see docs/LIBREMODE.md §5). Four rule types:
// "speed_multiplier" (M220), "flow_multiplier" (M221), "fan_override" (M106/M107), "z_offset"
// (SET_GCODE_OFFSET). Each rule also carries schema v2's "mode" (global or by_tool, edited via the
// chart's GLOBAL/BY TOOL toggle — see render_expert_gcode_reprocessor_chart()) — see
// ExpertGCodeReprocessor.cpp for what the engine does with all of this. Unknown rule types
// already present in the saved JSON (written by
// a newer build) are round-tripped verbatim in m_expert_reprocessor.unknown_rules so this build
// never destroys rules it doesn't understand.
//
// s216: no more own floating window (dropped the ImGui::Begin/End pair that used to wrap this
// whole function). Now called from render_legend()'s early-return branch only when m_view_type ==
// EViewType::GCodeReprocessor is selected in the legend's view-type combo — same integration as
// RealColor (see update_by_mode() for the gated push into view_type_items, and
// get_view_type_string() for the combo label). Renders straight into the already-open "Legend"
// ImGui window instead of a second floating one, per the user's request to stop having loose
// floating windows on screen.
//
// s215: dropped the old "Apply" button. It called schedule_background_process(), which turned out
// to be what was still prompting the user to reslice on every edit even after
// "expert_gcode_reprocessor_rules" was added to Print::steps_ignore (Print.cpp) to stop the
// config-diff invalidation — schedule_background_process() itself independently arms Plater's
// restart timer and visibly asks for a re-slice, and there was never a real reason for this panel
// to touch the background process at all: run_expert_gcode_reprocessor()'s only call site
// (BackgroundSlicingProcess::finalize_gcode()) always reads "expert_gcode_reprocessor_rules"
// fresh, straight from project_config, at export time. So all this panel needs to do is keep that
// config key up to date — every control below now saves immediately on change (the `changed`
// accumulator + the save block at the bottom) instead of waiting for a button click. The warning
// dialog moved with it: it now fires on the master `enabled` toggle's OFF->ON transition instead
// of on a button click, since firing it on every micro-edit (e.g. every frame while dragging a
// slider) would spam a blocking modal.
void GCodeViewer::render_expert_gcode_reprocessor_panel()
{
    if (!wxGetApp().app_config->get_bool("neotko_libre_mode"))
        return;

    using json = nlohmann::json;

    if (!m_expert_reprocessor.loaded_from_config) {
        m_expert_reprocessor.loaded_from_config = true;
        std::string raw;
        if (wxGetApp().preset_bundle->project_config.has("expert_gcode_reprocessor_rules"))
            raw = wxGetApp().preset_bundle->project_config.opt_string("expert_gcode_reprocessor_rules");
        if (!raw.empty()) {
            try {
                json root = json::parse(raw);
                m_expert_reprocessor.enabled = root.value("enabled", true);
                if (root.contains("rules") && root["rules"].is_array()) {
                    for (const auto& r : root["rules"]) {
                        const std::string rule_type = (r.is_object() && r.contains("type") && r["type"].is_string())
                            ? r["type"].get<std::string>() : std::string();
                        const bool by_tool = r.is_object() && r.value("mode", std::string("global")) == "by_tool";
                        if (rule_type == "speed_multiplier") {
                            ExpertReprocessorRule rule;
                            rule.enabled = r.value("enabled", true);
                            rule.by_tool = by_tool;
                            rule.tool = r.value("tool", 0);
                            rule.layer_from = r.value("layer_from", 0);
                            rule.layer_to = r.value("layer_to", -1);
                            rule.value = r.value("value", 100);
                            rule.avoid_wipetower = r.value("avoid_wipetower", false);
                            m_expert_reprocessor.rules.push_back(rule);
                        } else if (rule_type == "flow_multiplier") {
                            ExpertReprocessorFlowRule flow_rule;
                            flow_rule.enabled = r.value("enabled", true);
                            flow_rule.by_tool = by_tool;
                            flow_rule.tool = r.value("tool", 0);
                            flow_rule.layer_from = r.value("layer_from", 0);
                            flow_rule.layer_to = r.value("layer_to", -1);
                            flow_rule.value = r.value("value", 100);
                            flow_rule.avoid_wipetower = r.value("avoid_wipetower", false);
                            m_expert_reprocessor.flow_rules.push_back(flow_rule);
                        } else if (rule_type == "fan_override") {
                            ExpertReprocessorFanRule fan_rule;
                            fan_rule.enabled = r.value("enabled", true);
                            fan_rule.by_tool = by_tool;
                            fan_rule.tool = r.value("tool", 0);
                            fan_rule.layer_from = r.value("layer_from", 0);
                            fan_rule.layer_to = r.value("layer_to", -1);
                            fan_rule.value = r.value("value", 255);
                            fan_rule.avoid_wipetower = r.value("avoid_wipetower", false);
                            m_expert_reprocessor.fan_rules.push_back(fan_rule);
                        } else if (rule_type == "z_offset") {
                            ExpertReprocessorOffsetRule offset_rule;
                            offset_rule.enabled = r.value("enabled", true);
                            offset_rule.by_tool = by_tool;
                            offset_rule.tool = r.value("tool", 0);
                            offset_rule.layer_from = r.value("layer_from", 0);
                            offset_rule.layer_to = r.value("layer_to", -1);
                            offset_rule.value = r.value("value", 0.0);
                            offset_rule.avoid_wipetower = r.value("avoid_wipetower", false);
                            m_expert_reprocessor.offset_rules.push_back(offset_rule);
                        } else {
                            m_expert_reprocessor.unknown_rules.push_back(r);
                        }
                    }
                }
            } catch (const std::exception&) {
                // corrupt or foreign JSON: start from an empty rule list rather than crash the panel
            }
        }
    }

    ImGuiWrapper& imgui = *wxGetApp().imgui();

    const std::string warning_text = _u8L("PRO: edits real G-code. Wrong values can damage the machine.");
    ImGui::TextColored(ImVec4(1.0f, 0.55f, 0.1f, 1.0f), "%s", warning_text.c_str());

    bool changed = false;

    // NEOTKO_GCODE_REPROCESSOR (s215): master ON/OFF — see reprocessor_globally_enabled() in
    // ExpertGCodeReprocessor.cpp for the engine-side short-circuit this drives. Warning fires only
    // on the OFF->ON transition, not on every edit below.
    const bool was_enabled = m_expert_reprocessor.enabled;
    if (imgui.checkbox(_L("Reprocessor enabled"), m_expert_reprocessor.enabled)) {
        changed = true;
        if (!was_enabled && m_expert_reprocessor.enabled)
            warning_catcher(wxGetApp().mainframe,
                _L("You are about to enable direct G-code modification (speed/flow/fan/Z-offset "
                   "override). Incorrectly configured rules can damage the machine or ruin the "
                   "print. Only continue if you know what you are doing."));
    }

    // NEOTKO_GCODE_REPROCESSOR: engine/storage stay 0-based (matches build_layer_line_ranges in
    // ExpertGCodeReprocessor.cpp), but the slider the user actually looks at is 1-based ("Layer
    // 1" for the first layer) — display/edit fields below are +1'd so what you type here matches
    // what you see on the slider.
    const int current_layer = static_cast<int>(m_layers_z_range[1]);
    imgui.text(_L("Current layer") + ": " + std::to_string(current_layer + 1));

    ImGui::Separator();
    changed |= render_expert_gcode_reprocessor_chart();

    // NEOTKO_GCODE_REPROCESSOR (s216c): the per-type checkbox/DragInt/X rows and their "+ Add
    // rule at current layer" buttons that used to live here are GONE — the chart above is now the
    // only editor (drag an endpoint to move a rule, click its value badge in the summary to edit
    // the number, right-click an empty spot to add, right-click a point to delete). Removed at
    // the user's explicit request once the chart covered full CRUD, rather than keeping both UIs
    // in parallel. `render_expert_reprocessor_mode_row()` (the shared "By tool" checkbox+combo
    // row those loops used) was deleted with them — nothing else called it.
    //
    // NEOTKO_GCODE_REPROCESSOR (s215): no more "Apply" button — every control above already fed
    // into `changed`, so just re-serialize and save now if anything did. See the doc comment at
    // the top of this function for why this no longer calls schedule_background_process().
    if (changed) {
        json root;
        root["reprocessor_version"] = 3; // v3 (s216i): + "avoid_wipetower" per rule (v2 was s215: "mode"/"tool" per rule, root "enabled", "flow_multiplier"/"z_offset" types)
        root["enabled"] = m_expert_reprocessor.enabled;
        json rules_arr = json::array();
        for (const ExpertReprocessorRule& rule : m_expert_reprocessor.rules) {
            json r;
            r["type"] = "speed_multiplier";
            r["enabled"] = rule.enabled;
            r["mode"] = rule.by_tool ? "by_tool" : "global";
            if (rule.by_tool)
                r["tool"] = rule.tool;
            r["layer_from"] = rule.layer_from;
            r["layer_to"] = rule.layer_to;
            r["value"] = rule.value;
            r["avoid_wipetower"] = rule.avoid_wipetower;
            rules_arr.push_back(r);
        }
        for (const ExpertReprocessorFlowRule& rule : m_expert_reprocessor.flow_rules) {
            json r;
            r["type"] = "flow_multiplier";
            r["enabled"] = rule.enabled;
            r["mode"] = rule.by_tool ? "by_tool" : "global";
            if (rule.by_tool)
                r["tool"] = rule.tool;
            r["layer_from"] = rule.layer_from;
            r["layer_to"] = rule.layer_to;
            r["value"] = rule.value;
            r["avoid_wipetower"] = rule.avoid_wipetower;
            rules_arr.push_back(r);
        }
        for (const ExpertReprocessorFanRule& rule : m_expert_reprocessor.fan_rules) {
            json r;
            r["type"] = "fan_override";
            r["enabled"] = rule.enabled;
            r["mode"] = rule.by_tool ? "by_tool" : "global";
            if (rule.by_tool)
                r["tool"] = rule.tool;
            r["layer_from"] = rule.layer_from;
            r["layer_to"] = rule.layer_to;
            r["value"] = rule.value;
            r["avoid_wipetower"] = rule.avoid_wipetower;
            rules_arr.push_back(r);
        }
        for (const ExpertReprocessorOffsetRule& rule : m_expert_reprocessor.offset_rules) {
            json r;
            r["type"] = "z_offset";
            r["enabled"] = rule.enabled;
            r["mode"] = rule.by_tool ? "by_tool" : "global";
            if (rule.by_tool)
                r["tool"] = rule.tool;
            r["layer_from"] = rule.layer_from;
            r["layer_to"] = rule.layer_to;
            r["value"] = rule.value;
            r["avoid_wipetower"] = rule.avoid_wipetower;
            rules_arr.push_back(r);
        }
        for (const auto& unknown : m_expert_reprocessor.unknown_rules)
            rules_arr.push_back(unknown);
        root["rules"] = rules_arr;

        wxGetApp().preset_bundle->project_config.set_key_value("expert_gcode_reprocessor_rules", new ConfigOptionString(root.dump()));
    }
}

// NEOTKO_GCODE_REPROCESSOR (s216 Fase 2, interactive s216b, sole editor s216c) — visual editor:
// GLOBAL/BY TOOL toggle + bar chart (columns = tools T0..T(n-1), one lane per rule type, colored
// FAN=green/SPEED=blue/FLOW=orange/OFFSET=magenta) + a plain-text summary underneath. The bars are
// LIVE: dragging an endpoint dot rewrites that rule's layer_from/layer_to directly in
// m_expert_reprocessor, clicking a summary row's value badge opens a popup to type its number,
// right-clicking empty chart space opens an "add rule here" popup, and right-clicking an existing
// point opens a "delete this rule" popup. Returns true when an edit was committed (drag released,
// value typed, rule added/deleted) so the caller folds it into the panel's auto-save accumulator —
// deliberately NOT true on every dragged frame, to avoid re-serializing the JSON at mouse-move
// frequency.
//
// Drawn with raw ImDrawList calls; the chart body itself is an InvisibleButton so it owns the
// mouse (hover/click/drag) inside its rect without fighting the Legend window. Layout runs in two
// passes: lane layout stamps each entry's screen-x (lane_cx) first, the interaction pass hit-tests
// and possibly mutates the layer values, and only then the draw pass computes final endpoint
// positions — so a dragged dot renders at its new position with no one-frame lag. Tool numbering
// is 0-based (T0..T(n-1)) to match the real gcode T<n> command — NOT 1-based like the layer
// fields in this panel. This is now the ONLY editor for the reprocessor's rules (s216c): the
// per-type checkbox/DragInt rows this chart replaced are gone, along with the "By tool"
// checkbox+combo row they shared (render_expert_reprocessor_mode_row(), deleted with them).
bool GCodeViewer::render_expert_gcode_reprocessor_chart()
{
    ImGuiWrapper& imgui = *wxGetApp().imgui();
    const float scale = m_scale;
    bool changed = false;

    enum class RuleKind : int { Speed = 0, Flow = 1, Fan = 2, Offset = 3 };
    struct ChartEntry
    {
        RuleKind kind;
        int index;      // index inside its own rule-type vector — stable drag identity across frames
        bool by_tool;
        int tool;
        int layer_from; // 0-based, matches the engine
        int layer_to;   // 0-based, -1 == to end of file
        std::string value_label; // pre-formatted, e.g. "80%", "S110", "Z-0.03mm"
        // NEOTKO_GCODE_REPROCESSOR "Avoid Wipetower" (s216i) — drives the gold halo in the draw
        // pass below and the "Skip WT"/"Don't Skip WT" toggle in the right-click "delete this
        // rule" popup (s216j: moved there from the value-edit popup, see that popup's handler).
        // Positional brace-init below (entries.push_back({...})) only supplies members up through
        // this one — MUST be set explicitly at all 4 call sites, or it silently defaults to false
        // (no compile error) for that rule type only.
        bool avoid_wipetower = false;
        float lane_cx = 0.0f;    // screen-x of this entry's lane, stamped by the lane layout pass
        bool placed = false;     // false = filtered out by the current GLOBAL/BY TOOL view
    };

    // NOTE: `index` is the position in the FULL vector (not just among enabled rules) so it can
    // address the rule directly when a drag commits.
    std::vector<ChartEntry> entries;
    for (int i = 0; i < (int)m_expert_reprocessor.rules.size(); ++i) {
        const ExpertReprocessorRule& r = m_expert_reprocessor.rules[i];
        if (r.enabled)
            entries.push_back({ RuleKind::Speed, i, r.by_tool, r.tool, r.layer_from, r.layer_to, std::to_string(r.value) + "%", r.avoid_wipetower });
    }
    for (int i = 0; i < (int)m_expert_reprocessor.flow_rules.size(); ++i) {
        const ExpertReprocessorFlowRule& r = m_expert_reprocessor.flow_rules[i];
        if (r.enabled)
            entries.push_back({ RuleKind::Flow, i, r.by_tool, r.tool, r.layer_from, r.layer_to, std::to_string(r.value) + "%", r.avoid_wipetower });
    }
    for (int i = 0; i < (int)m_expert_reprocessor.fan_rules.size(); ++i) {
        const ExpertReprocessorFanRule& r = m_expert_reprocessor.fan_rules[i];
        if (r.enabled)
            entries.push_back({ RuleKind::Fan, i, r.by_tool, r.tool, r.layer_from, r.layer_to, "S" + std::to_string(r.value), r.avoid_wipetower });
    }
    for (int i = 0; i < (int)m_expert_reprocessor.offset_rules.size(); ++i) {
        const ExpertReprocessorOffsetRule& r = m_expert_reprocessor.offset_rules[i];
        if (!r.enabled)
            continue;
        char buf[32];
        ::sprintf(buf, "Z%.2fmm", r.value);
        entries.push_back({ RuleKind::Offset, i, r.by_tool, r.tool, r.layer_from, r.layer_to, std::string(buf), r.avoid_wipetower });
    }

    // No early-out when empty anymore (s216b): the empty chart stays visible as the "right-click
    // to add" surface, with a hint drawn in the middle instead of rule bars.

    static const ColorRGBA kSpeedColor  = ColorRGBA(0.30f, 0.55f, 0.95f, 1.0f);
    static const ColorRGBA kFlowColor   = ColorRGBA(0.95f, 0.62f, 0.10f, 1.0f);
    static const ColorRGBA kFanColor    = ColorRGBA(0.35f, 0.72f, 0.32f, 1.0f);
    static const ColorRGBA kOffsetColor = ColorRGBA(0.75f, 0.22f, 0.62f, 1.0f);
    // NEOTKO_GCODE_REPROCESSOR "Avoid Wipetower" (s216i): permanent glow color for rules with
    // avoid_wipetower set, distinct from all 4 rule-type colors above and from the white
    // hover/drag halo below — gold/amber reads as "special property", not "selected".
    static const ColorRGBA kAvoidWipetowerColor = ColorRGBA(1.0f, 0.78f, 0.20f, 1.0f);
    auto kind_color = [](RuleKind k) -> const ColorRGBA& {
        switch (k) {
        case RuleKind::Speed: return kSpeedColor;
        case RuleKind::Flow:  return kFlowColor;
        case RuleKind::Fan:   return kFanColor;
        default:              return kOffsetColor;
        }
    };
    auto kind_name = [](RuleKind k) -> std::string {
        switch (k) {
        case RuleKind::Speed: return "SPEED";
        case RuleKind::Flow:  return "FLOW";
        case RuleKind::Fan:   return "FAN";
        default:              return "OFFSET";
        }
    };

    // GLOBAL / BY TOOL toggle — pure view filter (which subset of already-existing rules the
    // chart shows), does not touch any rule's own by_tool flag.
    //
    // s216d: a rule saved in the OTHER mode used to just vanish silently — chart_by_tool_mode
    // isn't persisted, so it always starts on BY TOOL, and a GLOBAL rule loaded from an old
    // project (or one saved with the pre-chart floating panel) would be there in
    // m_expert_reprocessor but invisible with no indication anything was hidden (found via a
    // real repro: a project_settings.config extracted straight from a saved .3mf had the rule,
    // JSON intact, but the chart showed empty on that project's default BY TOOL view). Fixed with
    // counts on the tab labels themselves, so a non-empty "other" tab is never silent.
    const bool by_tool_view = m_expert_reprocessor.chart_by_tool_mode;
    const int global_count = static_cast<int>(std::count_if(entries.begin(), entries.end(), [](const ChartEntry& e) { return !e.by_tool; }));
    const int by_tool_count = static_cast<int>(entries.size()) - global_count;
    wxString global_label = _L("GLOBAL");
    if (global_count > 0)
        global_label += wxString::Format(" (%d)", global_count);
    wxString by_tool_label = _L("BY TOOL");
    if (by_tool_count > 0)
        by_tool_label += wxString::Format(" (%d)", by_tool_count);

    auto toggle_button = [&imgui](const wxString& label, bool active) {
        const ImVec4 base = active ? ImVec4(0.20f, 0.55f, 0.35f, 1.0f) : ImVec4(0.30f, 0.30f, 0.30f, 1.0f);
        const ImVec4 hover = active ? ImVec4(0.24f, 0.62f, 0.40f, 1.0f) : ImVec4(0.38f, 0.38f, 0.38f, 1.0f);
        ImGui::PushStyleColor(ImGuiCol_Button, base);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, hover);
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, hover);
        const bool clicked = imgui.button(label);
        ImGui::PopStyleColor(3);
        return clicked;
    };
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 999.0f); // pill-shaped segmented toggle
    if (toggle_button(global_label, !by_tool_view))
        m_expert_reprocessor.chart_by_tool_mode = false;
    ImGui::SameLine();
    if (toggle_button(by_tool_label, by_tool_view))
        m_expert_reprocessor.chart_by_tool_mode = true;
    ImGui::PopStyleVar();
    ImGui::Spacing();

    const int tool_count = by_tool_view ? std::max(1, static_cast<int>(m_extruders_count)) : 1;
    const int total_layers = std::max(1, static_cast<int>(m_layers.get_zs().size()));

    // bucket entries into columns (T0..T(n-1), or a single unlabeled column in GLOBAL mode).
    // Mutable pointers: the drag handler below refreshes the pointed-to entry so the draw pass
    // renders the moved bar the same frame.
    std::vector<std::vector<ChartEntry*>> columns(tool_count);
    for (ChartEntry& e : entries) {
        if (by_tool_view) {
            if (!e.by_tool || e.tool < 0 || e.tool >= tool_count)
                continue;
            columns[e.tool].push_back(&e);
        } else {
            if (e.by_tool)
                continue;
            columns[0].push_back(&e);
        }
    }

    ImDrawList* draw_list = ImGui::GetWindowDrawList();
    const float avail_width = std::max(1.0f, ImGui::GetContentRegionAvail().x);
    const float axis_label_w = 24.0f * scale; // room for the top/bottom layer-count scale text
    const float chart_width = std::max(40.0f * scale, avail_width - axis_label_w);
    const float chart_height = 130.0f * scale;
    const float column_width = chart_width / static_cast<float>(tool_count);
    const ImU32 white = ImGuiWrapper::to_ImU32(ColorRGBA::WHITE());
    const ImU32 dim = ImGuiWrapper::to_ImU32(ColorRGBA(1.0f, 1.0f, 1.0f, 0.55f));

    // column headers (T0..T(n-1)) — skipped in GLOBAL mode, there's only one unlabeled column
    const float header_h = by_tool_view ? (ImGui::GetTextLineHeight() + 4.0f * scale) : 0.0f;
    if (by_tool_view) {
        const ImVec2 header_origin = ImGui::GetCursorScreenPos();
        for (int t = 0; t < tool_count; ++t) {
            const std::string label = "T" + std::to_string(t);
            const ImVec2 text_size = ImGui::CalcTextSize(label.c_str());
            const float cx = header_origin.x + (t + 0.5f) * column_width;
            draw_list->AddText(ImVec2(cx - 0.5f * text_size.x, header_origin.y), dim, label.c_str());
        }
        ImGui::Dummy(ImVec2(avail_width, header_h));
    }

    const ImVec2 chart_min = ImGui::GetCursorScreenPos();
    const ImVec2 chart_max = ImVec2(chart_min.x + chart_width, chart_min.y + chart_height);

    // The chart body is a real (invisible) widget: it owns hover/click/drag inside its rect and
    // reserves the layout space that the old code reserved with a Dummy.
    ImGui::InvisibleButton("##reproc_chart_body", ImVec2(avail_width, chart_height));
    const bool chart_hovered = ImGui::IsItemHovered();

    auto layer_to_y = [chart_min, chart_max, total_layers](int layer_1based) {
        // NEOTKO_GCODE_REPROCESSOR (s216k): clamped — a rule can outlive the layer range it was
        // created against (e.g. the object got shorter after resizing), and without this an
        // out-of-range endpoint used to plot way outside the chart box, landing on top of
        // unrelated widgets above it where it could no longer be hovered, dragged, or
        // right-clicked to delete. Clamping keeps it pinned at the box edge, always reachable —
        // see the `oob` (out-of-bounds) check in the draw pass below for the gray coloring that
        // flags this state to the user.
        float t = (total_layers > 1) ? static_cast<float>(layer_1based - 1) / static_cast<float>(total_layers - 1) : 0.0f;
        t = std::clamp(t, 0.0f, 1.0f);
        return chart_max.y - t * (chart_max.y - chart_min.y);
    };
    auto y_to_layer = [chart_min, chart_max, total_layers](float y) { // inverse of layer_to_y, 1-based
        const float h = chart_max.y - chart_min.y;
        float t = (h > 0.0f) ? (chart_max.y - y) / h : 0.0f;
        t = std::clamp(t, 0.0f, 1.0f);
        return 1 + static_cast<int>(t * static_cast<float>(total_layers - 1) + 0.5f);
    };

    // lane layout pass — fixed lane order (Speed, Flow, Fan, Offset) so the same rule type always
    // lands in the same lane across columns; stamps each entry's lane_cx for the passes below
    for (int col = 0; col < tool_count; ++col) {
        std::array<std::vector<ChartEntry*>, 4> lanes;
        for (ChartEntry* e : columns[col])
            lanes[static_cast<int>(e->kind)].push_back(e);

        const int active_lanes = static_cast<int>(std::count_if(lanes.begin(), lanes.end(), [](const std::vector<ChartEntry*>& v) { return !v.empty(); }));
        if (active_lanes == 0)
            continue;
        const float lane_width = column_width / static_cast<float>(active_lanes);

        int lane_idx = 0;
        for (int k = 0; k < 4; ++k) {
            if (lanes[k].empty())
                continue;
            const float lane_cx = chart_min.x + col * column_width + (lane_idx + 0.5f) * lane_width;
            ++lane_idx;
            for (ChartEntry* e : lanes[k]) {
                e->lane_cx = lane_cx;
                e->placed = true;
            }
        }
    }

    // ---- interaction pass ----
    // Resolves a drag identity (kind ordinal + index) back to the ACTUAL rule's layer fields.
    // Returns nulls if the index no longer exists (rule deleted via its X button mid-frame).
    auto rule_range = [this](int kind, int idx) -> std::pair<int*, int*> {
        switch (kind) {
        case 0: if (idx >= 0 && idx < (int)m_expert_reprocessor.rules.size())        return { &m_expert_reprocessor.rules[idx].layer_from,        &m_expert_reprocessor.rules[idx].layer_to };        break;
        case 1: if (idx >= 0 && idx < (int)m_expert_reprocessor.flow_rules.size())   return { &m_expert_reprocessor.flow_rules[idx].layer_from,   &m_expert_reprocessor.flow_rules[idx].layer_to };   break;
        case 2: if (idx >= 0 && idx < (int)m_expert_reprocessor.fan_rules.size())    return { &m_expert_reprocessor.fan_rules[idx].layer_from,    &m_expert_reprocessor.fan_rules[idx].layer_to };    break;
        case 3: if (idx >= 0 && idx < (int)m_expert_reprocessor.offset_rules.size()) return { &m_expert_reprocessor.offset_rules[idx].layer_from, &m_expert_reprocessor.offset_rules[idx].layer_to }; break;
        }
        return { nullptr, nullptr };
    };

    // NEOTKO_GCODE_REPROCESSOR s299 — entrada manual de la capa. Con 1200 capas arrastrar el punto
    // no tiene resolucion: la altura del chart son ~200 px, asi que un pixel valen 6 capas y hay
    // numeros a los que sencillamente no se puede llegar con el raton. Ahora ademas de arrastrar
    // se puede TECLEAR el numero, con el mismo campo en dos sitios: el popup del boton derecho
    // sobre el punto y las insignias de capa de la fila de resumen.
    //
    // 🚨 Las capas se enseñan 1-based (como en toda esta ventana) y se guardan 0-based (como las
    // cuenta el motor), igual que hace el arrastre; y se recortan con los MISMOS topes que el
    // arrastre para que no haya dos verdades sobre que rango es valido.
    auto edit_layer_field = [this, &rule_range, total_layers, scale](int kind, int idx, int end) -> bool {
        auto [p_from, p_to] = rule_range(kind, idx);
        if (p_from == nullptr || p_to == nullptr)
            return false;

        bool edited = false;
        const std::string label = (end == 0) ? _u8L("From layer") : _u8L("To layer");
        int shown = (end == 0) ? *p_from + 1 : (*p_to < 0 ? total_layers : *p_to + 1);

        ImGui::SetNextItemWidth(110.0f * scale);
        if (ImGui::InputInt((label + "##reproc_layer_edit").c_str(), &shown, 1, 10,
                            ImGuiInputTextFlags_AutoSelectAll)) {
            const int layer0 = shown - 1;
            if (end == 0) {
                const int to_eff = (*p_to < 0) ? total_layers - 1 : *p_to;
                *p_from = std::clamp(layer0, 0, to_eff);
            } else {
                const int v = std::clamp(layer0, *p_from, total_layers - 1);
                // Teclear la ultima capa significa lo mismo que soltar el punto arriba del todo:
                // "hasta el final del fichero", que el motor codifica como -1.
                *p_to = (v >= total_layers - 1) ? -1 : v;
            }
            edited = true;
        }

        if (end == 1) {
            bool to_end = (*p_to < 0);
            if (ImGui::Checkbox(_u8L("to END").c_str(), &to_end)) {
                // Al desmarcar, el rango se cierra en la penultima capa (la ultima ES "END"), nunca
                // por debajo de layer_from.
                *p_to = to_end ? -1 : std::max(*p_from, total_layers - 2);
                edited = true;
            }
        }
        return edited;
    };

    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const float hit_r = 8.0f * scale;
    ChartEntry* hover_entry = nullptr;
    int hover_end = 0;
    if (chart_hovered && m_expert_reprocessor.chart_drag_kind < 0) {
        float best = hit_r * hit_r;
        for (ChartEntry& e : entries) {
            if (!e.placed)
                continue;
            const float ys[2] = { layer_to_y(e.layer_from + 1), layer_to_y(e.layer_to < 0 ? total_layers : e.layer_to + 1) };
            for (int end = 0; end < 2; ++end) {
                const float dx = mouse.x - e.lane_cx;
                const float dy = mouse.y - ys[end];
                const float d2 = dx * dx + dy * dy;
                if (d2 < best) {
                    best = d2;
                    hover_entry = &e;
                    hover_end = end;
                }
            }
        }
        if (hover_entry != nullptr) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            const int shown = (hover_end == 0) ? hover_entry->layer_from + 1
                                               : (hover_entry->layer_to < 0 ? total_layers : hover_entry->layer_to + 1);
            // NEOTKO_GCODE_REPROCESSOR s299 — el tooltip anuncia la via de teclado; sin esto nadie
            // descubre que el boton derecho hace algo mas que borrar.
            ImGui::SetTooltip("%s %s %d — %s", kind_name(hover_entry->kind).c_str(), _u8L("layer").c_str(), shown,
                              _u8L("drag to move, right-click to type it").c_str());
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                m_expert_reprocessor.chart_drag_kind = static_cast<int>(hover_entry->kind);
                m_expert_reprocessor.chart_drag_index = hover_entry->index;
                m_expert_reprocessor.chart_drag_end = hover_end;
            }
        }
    }

    if (m_expert_reprocessor.chart_drag_kind >= 0) {
        auto [p_from, p_to] = rule_range(m_expert_reprocessor.chart_drag_kind, m_expert_reprocessor.chart_drag_index);
        if (p_from == nullptr || !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            // drop finished (or the rule vanished) — persist ONCE here, not per dragged frame
            if (p_from != nullptr)
                changed = true;
            m_expert_reprocessor.chart_drag_kind = -1;
            m_expert_reprocessor.chart_drag_index = -1;
        } else {
            const int layer0 = y_to_layer(mouse.y) - 1; // back to the engine's 0-based space
            if (m_expert_reprocessor.chart_drag_end == 0) {
                const int to_eff = (*p_to < 0) ? total_layers - 1 : *p_to;
                *p_from = std::clamp(layer0, 0, to_eff);
            } else {
                const int v = std::clamp(layer0, *p_from, total_layers - 1);
                *p_to = (v >= total_layers - 1) ? -1 : v; // dragging to the top snaps to "END"
            }
            // refresh the local copy so this same frame draws the moved bar
            for (ChartEntry& e : entries) {
                if (static_cast<int>(e.kind) == m_expert_reprocessor.chart_drag_kind && e.index == m_expert_reprocessor.chart_drag_index) {
                    e.layer_from = *p_from;
                    e.layer_to = *p_to;
                }
            }
            const int shown = (m_expert_reprocessor.chart_drag_end == 0) ? *p_from + 1
                                                                         : (*p_to < 0 ? total_layers : *p_to + 1);
            if (m_expert_reprocessor.chart_drag_end == 1 && *p_to < 0)
                ImGui::SetTooltip("%s", _u8L("END").c_str());
            else
                ImGui::SetTooltip("%s %d", _u8L("Layer").c_str(), shown);
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
            hover_entry = nullptr; // the drag ring below already highlights this dot
        }
    }

    // Right-click means two different things depending on where it lands: on an existing point
    // it offers to delete that rule; on empty chart space it offers to add a new one at that
    // spot. `hover_entry` is already the nearest-point hit-test from the block above — it's only
    // non-null here when no drag is in progress (see its guard), which is what we want: a right
    // click can't happen mid-left-drag anyway.
    if (chart_hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
        if (hover_entry != nullptr) {
            m_expert_reprocessor.chart_delete_kind = static_cast<int>(hover_entry->kind);
            m_expert_reprocessor.chart_delete_index = hover_entry->index;
            m_expert_reprocessor.chart_delete_end = hover_end; // NEOTKO_GCODE_REPROCESSOR s299
            ImGui::OpenPopup("##reproc_chart_delete");
        } else {
            m_expert_reprocessor.chart_add_tool = by_tool_view
                ? std::clamp(static_cast<int>((mouse.x - chart_min.x) / column_width), 0, tool_count - 1)
                : -1;
            m_expert_reprocessor.chart_add_layer = std::clamp(y_to_layer(mouse.y) - 1, 0, total_layers - 1);
            ImGui::OpenPopup("##reproc_chart_add");
        }
    }

    // ---- draw pass ----
    draw_list->AddRectFilled(chart_min, chart_max, ImGuiWrapper::to_ImU32(ColorRGBA(1.0f, 1.0f, 1.0f, 0.04f)), 4.0f * scale);
    for (int g = 1; g < 4; ++g) { // faint quarter gridlines
        const float gy = chart_min.y + g * 0.25f * (chart_max.y - chart_min.y);
        draw_list->AddLine(ImVec2(chart_min.x, gy), ImVec2(chart_max.x, gy), ImGuiWrapper::to_ImU32(ColorRGBA(1.0f, 1.0f, 1.0f, 0.06f)));
    }
    for (int t = 1; t < tool_count; ++t) {
        const float cx = chart_min.x + t * column_width;
        draw_list->AddLine(ImVec2(cx, chart_min.y), ImVec2(cx, chart_max.y), ImGuiWrapper::to_ImU32(ColorRGBA(1.0f, 1.0f, 1.0f, 0.10f)));
    }
    draw_list->AddRect(chart_min, chart_max, ImGuiWrapper::to_ImU32(ColorRGBA(1.0f, 1.0f, 1.0f, 0.35f)), 4.0f * scale);

    // subtle marker for the layer the preview slider is on ("Current layer" readout above)
    {
        const float cy = layer_to_y(static_cast<int>(m_layers_z_range[1]) + 1);
        draw_list->AddLine(ImVec2(chart_min.x, cy), ImVec2(chart_max.x, cy), ImGuiWrapper::to_ImU32(ColorRGBA(1.0f, 1.0f, 1.0f, 0.18f)));
    }

    // y-axis scale: bottom = layer 1, top = last layer
    draw_list->AddText(ImVec2(chart_max.x + 4.0f * scale, chart_min.y - 0.5f * ImGui::GetTextLineHeight()), dim, std::to_string(total_layers).c_str());
    draw_list->AddText(ImVec2(chart_max.x + 4.0f * scale, chart_max.y - 0.5f * ImGui::GetTextLineHeight()), dim, "1");

    bool any_placed = false;
    for (const ChartEntry& e : entries)
        any_placed |= e.placed;
    if (!any_placed) {
        // s216d: distinguish "genuinely no rules" from "rules exist, just not in this
        // GLOBAL/BY TOOL view" — the second case used to look identical to the first, which is
        // exactly what made a loaded rule look silently missing.
        const std::string hint = entries.empty()
            ? _u8L("Right-click to add a rule")
            : (by_tool_view ? _u8L("No by-tool rules — click GLOBAL above") : _u8L("No global rules — click BY TOOL above"));
        const ImVec2 ts = ImGui::CalcTextSize(hint.c_str());
        draw_list->AddText(ImVec2(0.5f * (chart_min.x + chart_max.x) - 0.5f * ts.x, 0.5f * (chart_min.y + chart_max.y) - 0.5f * ts.y),
                           ImGuiWrapper::to_ImU32(ColorRGBA(1.0f, 1.0f, 1.0f, 0.35f)), hint.c_str());
    }

    // NEOTKO_GCODE_REPROCESSOR (s216k): neutral gray for an endpoint whose referenced layer no
    // longer exists (object got shorter after this rule was created) — paired with the clamp in
    // layer_to_y() above, which keeps such a point pinned at the box edge instead of off-screen.
    static const ColorRGBA kOutOfRangeColor = ColorRGBA(0.55f, 0.55f, 0.55f, 1.0f);

    const bool dragging = m_expert_reprocessor.chart_drag_kind >= 0;
    for (const ChartEntry& e : entries) {
        if (!e.placed)
            continue;
        const float y_from = layer_to_y(e.layer_from + 1);
        const float y_to = layer_to_y(e.layer_to < 0 ? total_layers : e.layer_to + 1);
        const bool from_oob = (e.layer_from + 1) > total_layers || (e.layer_from + 1) < 1;
        const bool to_oob = e.layer_to >= 0 && ((e.layer_to + 1) > total_layers || (e.layer_to + 1) < 1); // layer_to<0 == "END", always in range
        const ImU32 from_color = ImGuiWrapper::to_ImU32(from_oob ? kOutOfRangeColor : kind_color(e.kind));
        const ImU32 to_color = ImGuiWrapper::to_ImU32(to_oob ? kOutOfRangeColor : kind_color(e.kind));
        const ImU32 line_color = (from_oob || to_oob) ? ImGuiWrapper::to_ImU32(kOutOfRangeColor) : ImGuiWrapper::to_ImU32(kind_color(e.kind));
        // NEOTKO_GCODE_REPROCESSOR "Avoid Wipetower" (s216i): permanent gold glow underneath the
        // normal line — a wider, translucent duplicate, same fake-glow technique as the white
        // hover/drag halo below but always-on rather than interaction-only.
        if (e.avoid_wipetower)
            draw_list->AddLine(ImVec2(e.lane_cx, y_from), ImVec2(e.lane_cx, y_to), ImGuiWrapper::to_ImU32(ColorRGBA(kAvoidWipetowerColor.r(), kAvoidWipetowerColor.g(), kAvoidWipetowerColor.b(), 0.45f)), 8.0f * scale);
        draw_list->AddLine(ImVec2(e.lane_cx, y_from), ImVec2(e.lane_cx, y_to), line_color, 4.0f * scale);
        const float ys[2] = { y_from, y_to };
        const ImU32 end_colors[2] = { from_color, to_color };
        for (int end = 0; end < 2; ++end) {
            const bool hot = (&e == hover_entry && end == hover_end) ||
                             (dragging && static_cast<int>(e.kind) == m_expert_reprocessor.chart_drag_kind &&
                              e.index == m_expert_reprocessor.chart_drag_index && end == m_expert_reprocessor.chart_drag_end);
            // Gold halo first (permanent, if avoid_wipetower), white "hot" halo on top of that (if
            // hovered/dragged) — different colors/sizes so both can show at once without clashing.
            if (e.avoid_wipetower)
                draw_list->AddCircleFilled(ImVec2(e.lane_cx, ys[end]), 7.5f * scale, ImGuiWrapper::to_ImU32(ColorRGBA(kAvoidWipetowerColor.r(), kAvoidWipetowerColor.g(), kAvoidWipetowerColor.b(), 0.55f)));
            if (hot) // white halo behind the grabbed/hovered dot
                draw_list->AddCircleFilled(ImVec2(e.lane_cx, ys[end]), 6.5f * scale, ImGuiWrapper::to_ImU32(ColorRGBA(1.0f, 1.0f, 1.0f, 0.9f)));
            draw_list->AddCircleFilled(ImVec2(e.lane_cx, ys[end]), 4.0f * scale, end_colors[end]);
        }
        // start-layer number, drawn just below the lower endpoint (mockup's "22"/"13"/"7")
        const std::string from_label = std::to_string(e.layer_from + 1);
        const ImVec2 label_size = ImGui::CalcTextSize(from_label.c_str());
        draw_list->AddText(ImVec2(e.lane_cx - 0.5f * label_size.x, std::max(y_from, y_to) + 4.0f * scale), from_color, from_label.c_str());
    }

    // reserve layout space for the from-labels, which spill a little below the chart body
    const float bottom_label_h = ImGui::GetTextLineHeight() + 4.0f * scale;
    ImGui::Dummy(ImVec2(avail_width, bottom_label_h));

    // color legend row, manually laid out for the same reason as the chart above (mixing this
    // with ImGui::SameLine()-chained widgets is more fragile than just tracking an x cursor)
    {
        const ImVec2 legend_origin = ImGui::GetCursorScreenPos();
        const float sq = ImGui::GetTextLineHeight() * 0.6f;
        const float row_h = ImGui::GetTextLineHeight();
        float cx = legend_origin.x;
        auto draw_legend_item = [&](const ColorRGBA& color, const char* label) {
            draw_list->AddRectFilled(ImVec2(cx, legend_origin.y + 0.5f * (row_h - sq)), ImVec2(cx + sq, legend_origin.y + 0.5f * (row_h - sq) + sq), ImGuiWrapper::to_ImU32(color));
            cx += sq + 4.0f * scale;
            draw_list->AddText(ImVec2(cx, legend_origin.y), white, label);
            cx += ImGui::CalcTextSize(label).x + 16.0f * scale;
        };
        draw_legend_item(kFanColor, "FAN");
        draw_legend_item(kSpeedColor, "SPEED");
        draw_legend_item(kFlowColor, "FLOW");
        draw_legend_item(kOffsetColor, "OFFSET");
        ImGui::Dummy(ImVec2(avail_width, row_h));
    }

    // plain-text summary, grouped per column in the same fixed type order as the lanes above.
    // The layer range isn't editable here — dragging the chart dot handles that — but the
    // trailing value badge is: it's a small colored button that opens a popup with a numeric
    // field bound directly to that rule's value (percent / raw S / mm, matching its own clamp).
    ImGui::Spacing();
    for (int col = 0; col < tool_count; ++col) {
        if (columns[col].empty())
            continue;
        const std::string col_label = by_tool_view ? ("T" + std::to_string(col)) : std::string();
        bool first_row = true;
        for (int k = 0; k < 4; ++k) {
            for (const ChartEntry* e : columns[col]) {
                if (static_cast<int>(e->kind) != k)
                    continue;
                const std::string to_str = (e->layer_to < 0) ? std::string("END") : std::to_string(e->layer_to + 1);
                std::string prefix;
                if (!col_label.empty())
                    prefix = (first_row ? col_label : std::string(col_label.size(), ' ')) + "  ";
                prefix += kind_name(e->kind);
                first_row = false;

                imgui.text(prefix);
                ImGui::SameLine(0.0f, 6.0f * scale);

                // NEOTKO_GCODE_REPROCESSOR s299 — los dos numeros del rango dejan de ser texto muerto:
                // son insignias que abren un campo numerico (edit_layer_field). Es la via de teclado
                // para lo que hasta ahora solo se podia arrastrar en el chart, que con 1200 capas no
                // llega: la caja mide ~200 px, o sea 6 capas por pixel.
                ImGui::PushID(static_cast<int>(e->kind) * 100000 + e->index);
                const ColorRGBA& kc_layer = kind_color(e->kind);
                auto layer_badge = [&](int end, const std::string& text, const char* popup_id) {
                    ImGui::PushStyleColor(ImGuiCol_Button,        ImGuiWrapper::to_ImU32(ColorRGBA(kc_layer.r(), kc_layer.g(), kc_layer.b(), 0.14f)));
                    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImGuiWrapper::to_ImU32(ColorRGBA(kc_layer.r(), kc_layer.g(), kc_layer.b(), 0.32f)));
                    ImGui::PushStyleColor(ImGuiCol_ButtonActive,  ImGuiWrapper::to_ImU32(ColorRGBA(kc_layer.r(), kc_layer.g(), kc_layer.b(), 0.45f)));
                    ImGui::PushStyleColor(ImGuiCol_Text, white);
                    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 999.0f);
                    if (ImGui::SmallButton((text + "##" + popup_id).c_str()))
                        ImGui::OpenPopup(popup_id);
                    ImGui::PopStyleVar();
                    ImGui::PopStyleColor(4);
                    if (ImGui::IsItemHovered())
                        ImGui::SetTooltip("%s", _u8L("Click to type the layer number").c_str());
                    if (ImGui::BeginPopup(popup_id)) {
                        changed |= edit_layer_field(static_cast<int>(e->kind), e->index, end);
                        ImGui::EndPopup();
                    }
                };
                layer_badge(0, std::to_string(e->layer_from + 1), "reproc_lfrom");
                ImGui::SameLine(0.0f, 4.0f * scale);
                imgui.text(std::string("to"));
                ImGui::SameLine(0.0f, 4.0f * scale);
                layer_badge(1, to_str, "reproc_lto");
                ImGui::SameLine(0.0f, 4.0f * scale);
                imgui.text(std::string("-"));
                ImGui::SameLine(0.0f, 2.0f * scale);
                ImGui::PopID();

                ImGui::PushID(static_cast<int>(e->kind) * 100000 + e->index);
                const ColorRGBA& kc = kind_color(e->kind);
                ImGui::PushStyleColor(ImGuiCol_Button, ImGuiWrapper::to_ImU32(ColorRGBA(kc.r(), kc.g(), kc.b(), 0.30f)));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImGuiWrapper::to_ImU32(ColorRGBA(kc.r(), kc.g(), kc.b(), 0.45f)));
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImGuiWrapper::to_ImU32(ColorRGBA(kc.r(), kc.g(), kc.b(), 0.55f)));
                ImGui::PushStyleColor(ImGuiCol_Text, white);
                ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 999.0f);
                if (ImGui::Button(e->value_label.c_str()))
                    ImGui::OpenPopup("##edit_value");
                ImGui::PopStyleVar();
                ImGui::PopStyleColor(4);

                if (ImGui::BeginPopup("##edit_value")) {
                    imgui.text(kind_name(e->kind) + " " + _u8L("value"));
                    ImGui::SetNextItemWidth(90.0f * scale);
                    switch (e->kind) {
                    case RuleKind::Speed:
                        if (e->index < (int)m_expert_reprocessor.rules.size())
                            changed |= ImGui::DragInt("%##v", &m_expert_reprocessor.rules[e->index].value, 1.0f, 1, 300);
                        break;
                    case RuleKind::Flow:
                        if (e->index < (int)m_expert_reprocessor.flow_rules.size())
                            changed |= ImGui::DragInt("%##v", &m_expert_reprocessor.flow_rules[e->index].value, 1.0f, 20, 200);
                        break;
                    case RuleKind::Fan:
                        if (e->index < (int)m_expert_reprocessor.fan_rules.size())
                            changed |= ImGui::DragInt("S##v", &m_expert_reprocessor.fan_rules[e->index].value, 1.0f, 0, 255);
                        break;
                    case RuleKind::Offset:
                        if (e->index < (int)m_expert_reprocessor.offset_rules.size()) {
                            float vf = static_cast<float>(m_expert_reprocessor.offset_rules[e->index].value);
                            if (ImGui::DragFloat("mm##v", &vf, 0.01f, -0.3f, 0.3f, "%.2f")) {
                                m_expert_reprocessor.offset_rules[e->index].value = static_cast<double>(vf);
                                changed = true;
                            }
                        }
                        break;
                    }
                    ImGui::EndPopup();
                }
                ImGui::PopID();
            }
        }
    }

    // "add rule here" popup (opened by the right-click-on-empty-space handler in the interaction
    // pass above). The new rule is pushed AFTER the summary loop so no ChartEntry pointer into
    // `entries` is ever read past a push_back; it shows up in the chart next frame.
    int pending_kind = -1;
    if (ImGui::BeginPopup("##reproc_chart_add")) {
        std::string where = _u8L("Add rule at layer") + " " + std::to_string(m_expert_reprocessor.chart_add_layer + 1);
        if (m_expert_reprocessor.chart_add_tool >= 0)
            where += "  -  T" + std::to_string(m_expert_reprocessor.chart_add_tool);
        imgui.text(where);
        ImGui::Separator();
        for (int k = 0; k < 4; ++k) {
            const RuleKind kind = static_cast<RuleKind>(k);
            ImGui::PushStyleColor(ImGuiCol_Text, ImGuiWrapper::to_ImU32(kind_color(kind)));
            if (ImGui::Selectable(("+ " + kind_name(kind)).c_str()))
                pending_kind = k;
            ImGui::PopStyleColor();
        }
        ImGui::EndPopup();
    }
    if (pending_kind >= 0) {
        const bool add_by_tool = m_expert_reprocessor.chart_add_tool >= 0;
        const int add_tool = std::max(0, m_expert_reprocessor.chart_add_tool);
        const int add_from = m_expert_reprocessor.chart_add_layer;
        // layer_to stays at its default -1 ("END") — one drag on the new top dot sets the range
        switch (pending_kind) {
        case 0: { ExpertReprocessorRule r;       r.by_tool = add_by_tool; r.tool = add_tool; r.layer_from = add_from; m_expert_reprocessor.rules.push_back(r);        break; }
        case 1: { ExpertReprocessorFlowRule r;   r.by_tool = add_by_tool; r.tool = add_tool; r.layer_from = add_from; m_expert_reprocessor.flow_rules.push_back(r);   break; }
        case 2: { ExpertReprocessorFanRule r;    r.by_tool = add_by_tool; r.tool = add_tool; r.layer_from = add_from; m_expert_reprocessor.fan_rules.push_back(r);    break; }
        default: { ExpertReprocessorOffsetRule r; r.by_tool = add_by_tool; r.tool = add_tool; r.layer_from = add_from; m_expert_reprocessor.offset_rules.push_back(r); break; }
        }
        changed = true;
    }

    // "delete this rule" popup (opened by the right-click-on-a-point handler above). Deletion is
    // deferred to here for the same reason the add case defers its push_back — erasing mid-loop
    // would invalidate other entries' indices while they're still being iterated above.
    bool pending_delete = false;
    if (ImGui::BeginPopup("##reproc_chart_delete")) {
        std::string label = "?";
        for (const ChartEntry& e : entries) {
            if (static_cast<int>(e.kind) == m_expert_reprocessor.chart_delete_kind && e.index == m_expert_reprocessor.chart_delete_index) {
                const std::string to_str = (e.layer_to < 0) ? std::string("END") : std::to_string(e.layer_to + 1);
                label = kind_name(e.kind) + " " + std::to_string(e.layer_from + 1) + " to " + to_str + " - " + e.value_label;
                break;
            }
        }
        imgui.text(label);
        ImGui::Separator();

        // NEOTKO_GCODE_REPROCESSOR s299 — teclear la capa DEL EXTREMO que se clico (chart_delete_end,
        // capturado con el clic derecho). Va lo primero porque es la accion no destructiva del popup;
        // borrar sigue abajo del todo, en rojo.
        {
            ImGui::PushID("reproc_popup_layer");
            changed |= edit_layer_field(m_expert_reprocessor.chart_delete_kind,
                                        m_expert_reprocessor.chart_delete_index,
                                        m_expert_reprocessor.chart_delete_end);
            ImGui::PopID();
            ImGui::Separator();
        }

        // NEOTKO_GCODE_REPROCESSOR "Avoid Wipetower" (s216j): moved here from the value-edit
        // popup after user feedback — this right-click-on-a-point popup is where they actually
        // looked for it, same "second button" they already use for delete. Addresses the rule via
        // chart_delete_kind/chart_delete_index, the same identity already captured for the delete
        // action below (RuleKind ordinal: 0=Speed, 1=Flow, 2=Fan, 3=Offset).
        bool* avoid_wt = nullptr;
        switch (m_expert_reprocessor.chart_delete_kind) {
        case 0: if (m_expert_reprocessor.chart_delete_index < (int)m_expert_reprocessor.rules.size())        avoid_wt = &m_expert_reprocessor.rules[m_expert_reprocessor.chart_delete_index].avoid_wipetower;        break;
        case 1: if (m_expert_reprocessor.chart_delete_index < (int)m_expert_reprocessor.flow_rules.size())   avoid_wt = &m_expert_reprocessor.flow_rules[m_expert_reprocessor.chart_delete_index].avoid_wipetower;   break;
        case 2: if (m_expert_reprocessor.chart_delete_index < (int)m_expert_reprocessor.fan_rules.size())    avoid_wt = &m_expert_reprocessor.fan_rules[m_expert_reprocessor.chart_delete_index].avoid_wipetower;    break;
        case 3: if (m_expert_reprocessor.chart_delete_index < (int)m_expert_reprocessor.offset_rules.size()) avoid_wt = &m_expert_reprocessor.offset_rules[m_expert_reprocessor.chart_delete_index].avoid_wipetower; break;
        }
        if (avoid_wt != nullptr) {
            if (ImGui::Selectable(*avoid_wt ? _u8L("Don't Skip WT").c_str() : _u8L("Skip WT").c_str())) {
                *avoid_wt = !*avoid_wt;
                changed = true;
            }
            ImGui::Separator();
        }

        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.95f, 0.35f, 0.35f, 1.0f)); // red-ish warning tone — this is destructive
        if (ImGui::Selectable(_u8L("Delete this rule").c_str()))
            pending_delete = true;
        ImGui::PopStyleColor();
        ImGui::EndPopup();
    }
    if (pending_delete) {
        auto erase_at = [](auto& vec, int idx) { if (idx >= 0 && idx < (int)vec.size()) vec.erase(vec.begin() + idx); };
        switch (m_expert_reprocessor.chart_delete_kind) {
        case 0: erase_at(m_expert_reprocessor.rules, m_expert_reprocessor.chart_delete_index); break;
        case 1: erase_at(m_expert_reprocessor.flow_rules, m_expert_reprocessor.chart_delete_index); break;
        case 2: erase_at(m_expert_reprocessor.fan_rules, m_expert_reprocessor.chart_delete_index); break;
        case 3: erase_at(m_expert_reprocessor.offset_rules, m_expert_reprocessor.chart_delete_index); break;
        }
        changed = true;
    }

    return changed;
}

void GCodeViewer::render_toolpaths_realcolor(int canvas_width, int canvas_height)
{
    // NEOTKO_PHOTOMODE_TAG s253: durante un export NO se emiten los paneles. Se dibujarían a mitad
    // del frame vivo (el export se dispara desde el pase de ImGui de uno de ellos) y además
    // acabarían dentro de la propia foto.
    if (!m_realcolor_export)
        render_realcolor_debug_panel();
    // NEOTKO_REALCOLOR_TAG s251b: ventana de usuario, no de debug. Se dibuja aquí, dentro del
    // render de RealColor, para que desaparezca sola al cambiar de vista — no tiene sentido dejar
    // abierto un editor de acabado óptico sobre la vista Feedrate.
    if (!m_realcolor_export) {
        render_realcolor_materials_panel();
        // NEOTKO_PHOTOMODE_TAG s253: al lado de la ventana de materiales y por el mismo motivo — se
        // dibuja dentro del render de RealColor para que desaparezca sola al cambiar de vista.
        render_photo_panel_realcolor();
#if NEOTKO_PRIVATE_GUI
        // NEOTKO_REALCOLOR_TAG 7-nov-2026 — Lupa: mismo sitio, desaparece sola fuera de RealColor.
        render_realcolor_lupa();
#endif
    }
    // 7-nov-2026 — PAUSA (barra de la Lupa): RealColor se para del todo; se dibuja la vista normal, rápida, también
    // al mover la cámara. La barra y la Lupa siguen. Al quitar la pausa vuelve RealColor (se rehace).
#if NEOTKO_PRIVATE_GUI
    if (m_realcolor_paused && !m_realcolor_export) {
        render_toolpaths();
        return;
    }
#endif

    GLCanvas3D* canvas = wxGetApp().plater()->get_current_canvas3D();

    // 🚨 NEOTKO_PHOTOMODE_TAG s253 (BUG s253b) — EL FRAMEBUFFER DEL LLAMANTE SE CAPTURA **AQUÍ**,
    // ARRIBA, ANTES DE QUE NADA LO TOQUE. Y ése es todo el asunto.
    //
    // En s253 cambié el `0` clavado del pase final por "el que tuviera el llamante"… leyendo el
    // binding EN EL PROPIO PASE FINAL. Para entonces lo atado es el FBO de ACUMULACIÓN, no el del
    // llamante. Resultado: el composite se pintaba dentro del acumulador y, como además quedaba
    // atado, **todo lo que venía después en el frame (leyenda, paneles, ImGui entero) se iba
    // también fuera de pantalla**.
    //
    // El síntoma no se parecía nada a la causa: la pantalla quedaba CONGELADA en el último frame
    // bueno, así que los botones "no respondían" y el desplegable "no cambiaba a RealColor" —
    // cuando en realidad todo funcionaba y se dibujaba en un sitio invisible. La sonda de ImGui
    // decía que la interfaz estaba sana, y tenía razón: el problema no era la ENTRADA, era la
    // SALIDA. La pista que lo destapó la dio el usuario: *"el texto de filament no cambia a real
    // color"* — un rótulo que no cambia es una pantalla congelada, no un botón roto.
    //
    // 🔑 LECCIÓN: "restaurar lo que tenía el llamante" sólo significa algo si se captura EN LA
    // FRONTERA DE ENTRADA de la función. Capturarlo a mitad no restaura nada: fotografía el estado
    // que tú mismo acabas de montar. s228 lo hizo bien en render_volumes_lit() —captura en la
    // primera línea—; yo copié la idea y no el sitio.
    GLint rc_caller_fbo = 0;
    glsafe(::glGetIntegerv(GL_FRAMEBUFFER_BINDING, &rc_caller_fbo));

    // camera actively moving: skip the FBO/cache pipeline entirely, same cheap flat render
    // every other view mode uses (extrusion_color() already treats RealColor like Tool, M1).
    // 🚨 NEOTKO_PHOTOMODE_TAG s253: `!m_realcolor_export` delante. Esta salida temprana dibuja
    // toolpaths PLANOS, sin RealColor. Si se dispara durante un export —y puede, porque el export
    // sale del pase de ImGui y la bandera de cámara puede seguir puesta— **el fichero sale con el
    // render plano y sin un solo aviso**. Es el candidato número uno a "el PNG no se parece a la
    // pantalla" (§10.4.1 del plan).
    if (!m_realcolor_export && canvas != nullptr && canvas->is_camera_moving()) {
        canvas->schedule_extra_frame(REALCOLOR_DEBOUNCE_MS);
        render_toolpaths();
        return;
    }

    if (!ensure_realcolor_fbos(canvas_width, canvas_height)) {
        render_toolpaths(); // FBOs failed (e.g. incomplete on this GPU) — fall back rather than render nothing
        return;
    }
    // NEOTKO_REALCOLOR_TAG s214 (PBR item 3, 09_HDR_ENVIRONMENT_PLAN.md): lazily (re)bakes the
    // procedural env textures — no-ops if they already exist and nothing invalidated them (see
    // render_realcolor_debug_panel(), which clears m_realcolor_env.valid on any tuning change).
    ensure_realcolor_env_textures(!m_realcolor_env.valid);

    const RealColorFingerprint fp = compute_realcolor_fingerprint(canvas_width, canvas_height);
    bool need_recompute = !m_realcolor_cache.valid || fp != m_realcolor_cache.fingerprint;
    // 7-nov-2026 — Pausa (barra de la Lupa): si la cámara, el tamaño y el rango de capas son los mismos, se
    // reutiliza la imagen aunque haya cambiado un TD o un color. Al quitar la pausa se marca inválida y se rehace.
#if NEOTKO_PRIVATE_GUI
    if (false && need_recompute && m_realcolor_paused && m_realcolor_cache.fingerprint.canvas_w == fp.canvas_w &&
        m_realcolor_cache.fingerprint.canvas_h == fp.canvas_h && m_realcolor_cache.fingerprint.view == fp.view &&
        m_realcolor_cache.fingerprint.proj == fp.proj &&
        m_realcolor_cache.fingerprint.layers_z_range[0] == fp.layers_z_range[0] &&
        m_realcolor_cache.fingerprint.layers_z_range[1] == fp.layers_z_range[1] &&
        m_realcolor_cache.fingerprint.moves_first == fp.moves_first && m_realcolor_cache.fingerprint.moves_last == fp.moves_last &&
        m_realcolor_cache.fingerprint.role_flags == fp.role_flags)
        need_recompute = false;   // la cámara y las capas mandan; el material espera a quitar la pausa
#endif

    if (need_recompute) {
        // NEOTKO_REALCOLOR_TAG: peel+accum passes render at supersampled resolution (matches
        // ensure_realcolor_fbos' sw/sh) — only the present pass below downsamples back to
        // canvas_width/canvas_height.
        const int sw = canvas_width * realcolor_supersample();
        const int sh = canvas_height * realcolor_supersample();
        GLShaderProgram* peel_shader = wxGetApp().get_shader("realcolor_peel");
        GLShaderProgram* accum_shader = wxGetApp().get_shader("realcolor_accum");
        if (peel_shader == nullptr || accum_shader == nullptr) {
            BOOST_LOG_TRIVIAL(error) << "GCodeViewer::render_toolpaths_realcolor: realcolor shaders not available";
            NEOTKO_LOG(REALCOLOR, "render_toolpaths_realcolor: shaders not available (peel=" << (peel_shader != nullptr) << " accum=" << (accum_shader != nullptr) << ") — falling back to flat render");
            render_toolpaths();
            return;
        }

        // seed the accumulator: slot 0 = black / fully transmissive, before any peel is applied
        // (front-to-back OVER accumulate starting condition: acc=0, transmittance=1)
        // NEOTKO_REALCOLOR_TAG: glClearBufferfv is GL3.0-core-only, no ARB/EXT counterpart
        // under the legacy profile — clear each attachment separately via
        // glDrawBuffer(single)+glClear instead (both core since GL1.0/2.0), then restore the
        // 2-target glDrawBuffers before the accumulate pass below.
        const GLenum realcolor_two_draw_bufs[2] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1 };
        glsafe(::glBindFramebuffer(GL_FRAMEBUFFER, m_realcolor_cache.accum_fbo[0]));
        glsafe(::glDrawBuffer(GL_COLOR_ATTACHMENT0));
        glsafe(::glClearColor(m_realcolor_tuning.accum_seed_gray, m_realcolor_tuning.accum_seed_gray, m_realcolor_tuning.accum_seed_gray, 1.f));
        glsafe(::glClear(GL_COLOR_BUFFER_BIT));
        glsafe(::glDrawBuffer(GL_COLOR_ATTACHMENT1));
        glsafe(::glClearColor(1.f, 1.f, 1.f, 1.f));
        glsafe(::glClear(GL_COLOR_BUFFER_BIT));
        glsafe(::glDrawBuffers(2, realcolor_two_draw_bufs));
        int accum_src = 0;

        NEOTKO_LOG(REALCOLOR, "render_toolpaths_realcolor: recompute at " << canvas_width << "x" << canvas_height);

        const Camera& camera = wxGetApp().plater()->get_camera();

        // NEOTKO_REALCOLOR_TAG: data-driven peel budget (M5) — ties the real cost to the
        // loaded print's own TD/thickness instead of always paying for REALCOLOR_N_MAX passes.
        // MATH FIX: the accum shader's early-exit fires once transmittance T drops below 0.02
        // (realcolor_accum.fs). For N stacked layers of thickness `min_layer_h`, Beer-Lambert
        // gives T = pow(0.1, N*min_layer_h/TD); solving pow(0.1, x) <= 0.02 for x gives
        // x >= log(0.02)/log(0.1) ~= 1.699, i.e. the margin needs to be >=1.7x, not 1.3x. The
        // old 1.3x only reached T~=0.05 at n_max — ABOVE the 0.02 threshold — so the loop always
        // hard-stopped at n_max without ever early-exiting, baking a permanent ~5% "ghost"
        // transparency into any genuinely-thick same-color region (reported as low-TD colors
        // "never quite going solid"). 1.8x leaves a small safety margin over the exact 1.699.
        const float max_td = *std::max_element(m_realcolor_materials.td.begin(), m_realcolor_materials.td.end());
        // NEOTKO_REALCOLOR_TAG: floored at 0.05mm — m_extrusions.ranges.height.min is the
        // GLOBAL minimum across the WHOLE loaded print, and PathBlend's per-scanline staircase
        // sub-layers can be far thinner than any real nominal layer height (observed via
        // neotko_realcolor.log: 0.011mm, vs a typical ~0.2mm layer). Left unfloored, that one
        // outlier explodes the "ideal" pass estimate below to ~329 for a TD~2mm material — far
        // past any sane budget — so every OTHER (normal-layer-height) region got starved of
        // passes too once REALCOLOR_N_MAX clamped it back down. This floor only restores correct
        // budgeting for the typical case; PathBlend's own convergence at its native sub-layer
        // granularity is a separate, harder problem — NEVER touch PathBlend's own geometry
        // generation as a side effect of this without confirming first.
        const float min_layer_h = (m_extrusions.ranges.height.min > 0.0f && m_extrusions.ranges.height.min < FLT_MAX)
            ? std::max(m_extrusions.ranges.height.min, 0.05f) : 0.1f;
        // NEOTKO 20-oct-2026: el presupuesto sale del alto de capa NOMINAL, no del más fino. Con subcapas de
        // 0,05 (PathBlend, Sandwich) la babosa pelaba 22 veces toda la pieza (log de Sebas). Ya no hace falta
        // tanto: en la última pasada lo que aún pasa se lo lleva el cordón (u_last_pass, §7.4.2 de
        // docs/WIP/REALCOLOR_LESSONS_FROM_REALVIEW.md), así que con menos capas no salen fantasmas.
        const float nominal_h = std::max((float)realcolor_nominal_layer_height(), min_layer_h);
        int n_max = std::clamp((int)std::ceil((max_td / std::max(nominal_h, 0.01f)) * 1.8f), 1, REALCOLOR_N_MAX);
        // Draft: como la vista de RealView (K = 6). La foto nunca va en draft.
        if (m_realcolor_draft && !m_realcolor_export)
            n_max = std::min(n_max, 6);
        NEOTKO_LOG(REALCOLOR, "render_toolpaths_realcolor: peel budget n_max=" << n_max << " (max_td=" << max_td << " min_layer_h=" << min_layer_h
                   << " nominal_h=" << nominal_h << " draft=" << (m_realcolor_draft ? 1 : 0) << " ss=" << realcolor_supersample() << ")");
        const auto rc_t0 = std::chrono::steady_clock::now();

        // NEOTKO_PHOTOMODE_TAG s253 — MAPA DE SOMBRAS, LLENADO CON LAS SHELLS.
        //
        // Va AQUÍ, antes del bucle de peel y una sola vez: el mapa no depende de la pasada. Los
        // ocluyentes son m_shells.volumes (la malla del objeto), que siguen cargadas aunque el
        // usuario tenga el check de "Shells" apagado — se usan sólo como geometría para la pasada
        // de profundidad, no se dibujan. Ver la nota larga en realcolor_peel.fs.
        //
        // La dirección se pasa EXPLÍCITA desde realcolor_light_dirs(), la misma fuente que alimenta
        // los uniforms del peel y el fingerprint. Es lo único que garantiza que la sombra y el
        // sombreado miren al mismo sitio cuando el modo foto mueva la luz.
        bool shadow_ok = false;
        {
            Vec3f key_dir_f, fill_dir_f;
            realcolor_light_dirs(key_dir_f, fill_dir_f);
            const Vec3d key_dir_w = key_dir_f.cast<double>();

            const size_t n_shell_volumes = m_shells.volumes.volumes.size();
            if (n_shell_volumes > 0)
                shadow_ok = render_shadow_map(m_shells.volumes, nullptr, /*partly_inside_enable*/ true, &key_dir_w);

            // Instrumentado desde el primer intento y no después de que falle: este camino puede
            // fallar de tres maneras que se ven IGUAL en pantalla (sin sombra) —que no haya shells
            // cargadas, que no haya shader/FBO, o que el bbox no sea utilizable— y distinguirlas a
            // ojo cuesta una compilación por hipótesis.
            NEOTKO_LOG(REALCOLOR, "render_toolpaths_realcolor: shadow map shells=" << n_shell_volumes
                       << " ok=" << (shadow_ok ? 1 : 0)
                       << " light=(" << key_dir_w.x() << "," << key_dir_w.y() << "," << key_dir_w.z() << ")"
                       << " texel_mm=" << m_shadow_texel_world_mm
                       << (n_shell_volumes == 0 ? "  <- SIN SHELLS: no hay ocluyente que proyectar" : ""));
        }

        for (int pass = 0; pass < n_max; ++pass) {
            const int cur = pass % 2;
            const int prev = 1 - cur;

            // --- peel pass: extract the next front-to-back layer of toolpath geometry ---
            glsafe(::glBindFramebuffer(GL_FRAMEBUFFER, m_realcolor_cache.peel_fbo[cur]));
            glsafe(::glViewport(0, 0, sw, sh));
            glsafe(::glClearColor(0.f, 0.f, 0.f, 0.f));
            glsafe(::glClearDepth(1.0));
            glsafe(::glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT));
            glsafe(::glEnable(GL_DEPTH_TEST));
            glsafe(::glDepthFunc(GL_LESS));
            glsafe(::glDepthMask(GL_TRUE));
            glsafe(::glDisable(GL_BLEND)); // straight overwrite — meta.a marks "written", not real alpha

            peel_shader->start_using();
            peel_shader->set_uniform("view_model_matrix", camera.get_view_matrix());
            peel_shader->set_uniform("projection_matrix", camera.get_projection_matrix());
            peel_shader->set_uniform("view_normal_matrix", (Matrix3d)Matrix3d::Identity());
            peel_shader->set_uniform("u_viewport", Vec2f((float)sw, (float)sh));
            peel_shader->set_uniform("u_has_prev_depth", pass > 0);
            // NEOTKO_REALCOLOR_TAG: live-tunable Fresnel/rim constants, see RealColorTuning
            // (GCodeViewer.hpp) — u_ambient_ground/sky and the ambient tints no longer reach this
            // shader directly (PBR item 3, 09_HDR_ENVIRONMENT_PLAN.md): they feed
            // realcolor_env_sample() when (re)baking the env textures below instead.
            peel_shader->set_uniform("u_fresnel_power", m_realcolor_tuning.fresnel_power);
            peel_shader->set_uniform("u_fresnel_strength", m_realcolor_tuning.fresnel_strength);
            peel_shader->set_uniform("u_fresnel_tint", m_realcolor_tuning.fresnel_tint);
            // NEOTKO_PHOTOMODE_TAG s253 (P0): dirección MUNDO de las dos luces, la mitad que s251c
            // dejó dentro del shader. Un solo set por pasada de peel: es constante para toda la
            // escena, no por sub-draw como u_bead_axis / u_thickness / u_finish.
            //
            // ⚠️ u_rc_light_key_dir lo declaran el .vs Y el .fs del peel (el .fs lo usa para el
            // lóbulo anisótropo de s251, que antes tenía su propia copia de la constante). Es el
            // MISMO programa enlazado, así que este único set_uniform alimenta a los dos — pero si
            // algún día se separan, hay que acordarse de que son dos declaraciones del mismo dato.
            {
                Vec3f key_dir, fill_dir;
                realcolor_light_dirs(key_dir, fill_dir);
                peel_shader->set_uniform("u_rc_light_key_dir", key_dir);
                peel_shader->set_uniform("u_rc_light_fill_dir", fill_dir);
            }
            // NEOTKO_REALCOLOR_TAG s251c: luz directa. Constantes para toda la escena (una sola
            // "sala de fotos"), así que aquí arriba y no en el bucle de sub-draws. Ver el
            // diagnóstico largo en 140/realcolor_peel.vs.
            peel_shader->set_uniform("u_light_key", m_realcolor_tuning.light_key);
            peel_shader->set_uniform("u_light_fill", m_realcolor_tuning.light_fill);
            peel_shader->set_uniform("u_light_spec", m_realcolor_tuning.light_spec);
            peel_shader->set_uniform("u_light_shininess", m_realcolor_tuning.light_shininess);
            peel_shader->set_uniform("u_light_wrap", m_realcolor_tuning.light_wrap);
            // NEOTKO_REALCOLOR_TAG s251d: aislador de términos, ver 140/realcolor_peel.fs.
            peel_shader->set_uniform("u_light_solo", m_realcolor_tuning.light_solo);
            // NEOTKO_REALCOLOR_TAG s251 (Fase 0 del brillo anisótropo): .x=fuerza (0 = neutro,
            // imagen bit-idéntica a s249b), .y=exponente del lóbulo, .z=confianza mínima del eje.
            // ⚠️ s251b: u_aniso YA NO se manda aquí — dejó de ser constante para toda la escena al
            // añadirle el multiplicador por FILAMENTO, y bajó al bucle de sub-draws junto a
            // u_finish, por la misma razón exacta y con el mismo truco de s249b: el dato ya está
            // delante en C++, así que el material se resuelve sin tocar un solo shader. Sólo
            // u_aniso_debug sigue aquí: es una herramienta de diagnóstico global, no una propiedad
            // del material.
            peel_shader->set_uniform("u_aniso_debug", m_realcolor_tuning.aniso_debug);
            // NEOTKO_REALCOLOR_TAG s243 (F1): hinchado de la extrusión, ver realcolor_peel.vs.
            // s243b: .x = flancos, .y = caras horizontales — son dos trabajos distintos y opuestos.
            // ⚠️ s249: YA NO se manda aquí. Dejó de ser constante para toda la escena al añadirle
            // la parte proporcional al ancho/altura del cordón y la excepción de silueta — ahora
            // se resuelve con realcolor_swell_mm() DENTRO del bucle de sub-draws, junto a
            // u_thickness y u_finish y por la misma razón que ellos.
            // NEOTKO_REALCOLOR_TAG s214 (PBR item 3): procedural env textures + world-space
            // camera position for the env-mirror reflection, see realcolor_peel.fs. Bound on
            // GL_TEXTURE1/2 — unit 0 is u_prev_meta below, only set from pass 1 onward, so no
            // collision even though these two are set unconditionally every pass.
            glsafe(::glActiveTexture(GL_TEXTURE1));
            glsafe(::glBindTexture(GL_TEXTURE_2D, m_realcolor_env.irradiance_tex));
            peel_shader->set_uniform("u_env_irradiance", 1);
            glsafe(::glActiveTexture(GL_TEXTURE2));
            glsafe(::glBindTexture(GL_TEXTURE_2D, m_realcolor_env.mirror_tex));
            peel_shader->set_uniform("u_env_mirror", 2);
            const Vec3f camera_pos_world = camera.get_position().cast<float>();
            peel_shader->set_uniform("u_camera_pos_world", camera_pos_world);

            // NEOTKO_PHOTOMODE_TAG s253: el mapa de sombras, en GL_TEXTURE3. Las unidades 0/1/2 ya
            // están ocupadas aquí (u_prev_meta, u_env_irradiance, u_env_mirror), y el 3 es el
            // primero libre en este shader.
            peel_shader->set_uniform("u_shadow_enabled", shadow_ok);
            if (shadow_ok) {
                glsafe(::glActiveTexture(GL_TEXTURE3));
                glsafe(::glBindTexture(GL_TEXTURE_2D, m_shadow_map_cache.depth_tex));
                peel_shader->set_uniform("u_shadow_map", 3);
                peel_shader->set_uniform("u_shadow_proj_view", m_shadow_light_proj_view);
                peel_shader->set_uniform("u_shadow_strength", REALCOLOR_SHADOW_STRENGTH);
                const float res = (float)std::max(m_shadow_map_cache.res, 1);
                peel_shader->set_uniform("u_shadow_texel", Vec2f(1.0f / res, 1.0f / res));
                // Téxel + relieve del cordón: los dos errores son independientes y se suman. Ver la
                // nota de REALCOLOR_SHADOW_BEAD_BIAS_MM.
                peel_shader->set_uniform("u_shadow_normal_bias_mm",
                                         m_shadow_texel_world_mm + REALCOLOR_SHADOW_BEAD_BIAS_MM);
                glsafe(::glActiveTexture(GL_TEXTURE0));
            }
            for (int t = 0; t < REALCOLOR_MAX_TOOLS; ++t) {
                const ColorRGB& c = m_realcolor_materials.rgb[t];
                peel_shader->set_uniform(("u_material_rgb[" + std::to_string(t) + "]").c_str(), std::array<float, 3>{ c.r(), c.g(), c.b() });
            }
            if (pass > 0) {
                // NEOTKO_REALCOLOR_TAG: samples the PREVIOUS pass's meta texture (tool_id,
                // thickness, eye_z, written), not peel_depth_tex — the peel-order comparison
                // now runs in linear eye-space depth (meta.b), not raw hardware Z, so it stays
                // correct across zoom levels. peel_depth_tex is still written (GL_DEPTH_ATTACHMENT,
                // real depth test) and still used later by present.fs for gl_FragDepth/occlusion
                // against shells — this only changes what the PEEL shader itself reads back.
                glsafe(::glActiveTexture(GL_TEXTURE0));
                glsafe(::glBindTexture(GL_TEXTURE_2D, m_realcolor_cache.peel_meta_tex[prev]));
                peel_shader->set_uniform("u_prev_meta", 0);
            }

            const int tool_id_loc = peel_shader->get_uniform_location("u_tool_id");
            const int thickness_loc = peel_shader->get_uniform_location("u_thickness");
            // NEOTKO_REALCOLOR_TAG s243 (F4): acabado por superficie, ver realcolor_surface_finish().
            const int finish_loc = peel_shader->get_uniform_location("u_finish");
            // NEOTKO_REALCOLOR_TAG s249: hinchado por path, ver realcolor_swell_mm().
            const int swell_loc = peel_shader->get_uniform_location("u_swell_mm");
            // NEOTKO_REALCOLOR_TAG s251: eje de impresión del path, ver realcolor_bead_axis().
            const int bead_axis_loc = peel_shader->get_uniform_location("u_bead_axis");
            // NEOTKO_REALCOLOR_TAG s251b: baja al bucle porque su .x lo escala el filamento.
            const int aniso_loc = peel_shader->get_uniform_location("u_aniso");
            // A5: Z de la primera capa. m_layers.get_zs() está ordenado ascendente, así que el
            // front() es la primera capa impresa. La tolerancia se toma de la propia altura del
            // path, no de una constante: con ALH la primera capa puede ser bastante más gruesa que
            // la nominal, y un epsilon fijo dejaría fuera justo los perfiles donde más se nota.
            const float first_layer_z = m_layers.empty() ? -1.0f : (float)m_layers.get_zs().front();
            const int position_id = peel_shader->get_attrib_location("v_position");
            const int normal_id = peel_shader->get_attrib_location("v_normal");

            for (TBuffer& buffer : m_buffers) {
                if (buffer.render_primitive_type != TBuffer::ERenderPrimitiveType::Triangle || !buffer.visible || !buffer.has_data())
                    continue;

                for (unsigned int ibuffer_id = 0; ibuffer_id < static_cast<unsigned int>(buffer.indices.size()); ++ibuffer_id) {
                    const IBuffer& i_buffer = buffer.indices[ibuffer_id];
                    glsafe(::glBindBuffer(GL_ARRAY_BUFFER, i_buffer.vbo));
                    if (position_id != -1) {
                        glsafe(::glVertexAttribPointer(position_id, buffer.vertices.position_size_floats(), GL_FLOAT, GL_FALSE, buffer.vertices.vertex_size_bytes(), (const void*)buffer.vertices.position_offset_bytes()));
                        glsafe(::glEnableVertexAttribArray(position_id));
                    }
                    if (normal_id != -1 && buffer.vertices.normal_size_floats() > 0) {
                        glsafe(::glVertexAttribPointer(normal_id, buffer.vertices.normal_size_floats(), GL_FLOAT, GL_FALSE, buffer.vertices.vertex_size_bytes(), (const void*)buffer.vertices.normal_offset_bytes()));
                        glsafe(::glEnableVertexAttribArray(normal_id));
                    }
                    glsafe(::glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, i_buffer.ibo));

                    // NEOTKO_REALCOLOR_TAG: draws each sub-draw individually using ITS OWN
                    // originating Path's real height (render_path.path_ids[i], populated
                    // alongside sizes/offsets in refresh_render_paths() — see RenderPath::
                    // path_ids in GCodeViewer.hpp). A color-batched RenderPath can merge
                    // sub-draws from many different Paths sharing one tool but DIFFERENT
                    // heights (e.g. a PathBlend ramp's graduated-height lines); the old
                    // glMultiDrawElements call used only the FIRST Path's height for the whole
                    // batch, silently applying the wrong Beer-Lambert thickness to every other
                    // sub-draw. tool_id is still safe to read once per RenderPath — RealColor's
                    // extrusion_color() groups purely by extruder_id, so every sub-draw in a
                    // given RenderPath already shares the same tool.
                    for (const RenderPath& render_path : buffer.render_paths) {
                        if (render_path.ibuffer_id != ibuffer_id)
                            continue;
                        if (tool_id_loc != -1)
                            peel_shader->set_uniform(tool_id_loc, (int)buffer.paths[render_path.path_id].extruder_id);
                        for (size_t i = 0; i < render_path.sizes.size(); ++i) {
                            const Path& sub_draw_path = buffer.paths[render_path.path_ids[i]];
                            if (thickness_loc != -1)
                                peel_shader->set_uniform(thickness_loc, sub_draw_path.height);
                            // NEOTKO_REALCOLOR_TAG s249 (vías 1+2): el hinchado baja aquí desde el
                            // preámbulo de la pasada. Depende del ancho, de la altura y del role de
                            // ESTE path, o sea de los tres datos que un RenderPath mezcla dentro de
                            // un mismo lote de color — mandarlo arriba volvería a promediar.
                            if (swell_loc != -1)
                                peel_shader->set_uniform(swell_loc,
                                    realcolor_swell_mm(sub_draw_path.width, sub_draw_path.height,
                                                       sub_draw_path.role, m_realcolor_tuning));
                            // NEOTKO_REALCOLOR_TAG s251 (Fase 0 del brillo anisótropo): el eje de
                            // impresión de ESTE path. Va por sub-draw por la misma razón que la
                            // altura y el acabado, pero aquí el argumento es aún más fuerte: el eje
                            // es LO ÚNICO que distingue una scanline de la de al lado dentro del
                            // mismo top, y un RenderPath las agrupa a todas por color. Mandarlo
                            // arriba no sería impreciso, sería exactamente lo contrario del efecto.
                            //
                            // 🔑 Y aquí está la guinda para sandwich: cada pasada del top va con su
                            // extrusor y su ángulo de relleno, luego cae en un Path distinto, luego
                            // lleva su propio eje. Las capas se diferencian por CÓMO se imprimieron,
                            // no sólo por el color.
                            if (bead_axis_loc != -1)
                                peel_shader->set_uniform(bead_axis_loc,
                                    realcolor_bead_axis(sub_draw_path.bead_axis_acc));
                            // NEOTKO_REALCOLOR_TAG s243 (F4): el acabado se manda POR SUB-DRAW, por
                            // la misma razón exacta que la altura (ver el comentario de arriba): un
                            // RenderPath agrupa por color y puede mezclar Paths de roles distintos
                            // — un perímetro externo y un bridge del mismo extrusor caen en el mismo
                            // lote. Leerlo una vez por RenderPath repetiría el bug que path_ids[]
                            // vino a arreglar, sólo que con el material en vez de con el grosor.
                            if (finish_loc != -1) {
                                // La primera capa se detecta por Z contra la Z más baja del print,
                                // con tolerancia de media altura del propio path: así una primera
                                // capa gruesa de ALH sigue entrando y la segunda sigue quedando fuera.
                                const float path_z = sub_draw_path.sub_paths.empty() ?
                                    -1.0f : sub_draw_path.sub_paths.front().first.position.z();
                                const bool is_first_layer = first_layer_z >= 0.0f && path_z >= 0.0f &&
                                    std::abs(path_z - first_layer_z) <= std::max(sub_draw_path.height * 0.5f, 1e-3f);
                                // NEOTKO_REALCOLOR_TAG s251b: el acabado del FILAMENTO de este
                                // sub-draw. extruder_id se lee del propio Path y no del RenderPath
                                // porque, aunque hoy un RenderPath agrupe por color y todos sus
                                // sub-draws compartan extrusor, leerlo del path es gratis y no
                                // depende de que esa invariante siga siendo cierta mañana.
                                const int mat_slot = std::min((int)sub_draw_path.extruder_id, 3);
                                const std::array<float, 2> finish =
                                    realcolor_surface_finish(sub_draw_path.role, is_first_layer, m_realcolor_tuning,
                                                             m_realcolor_materials.finish[mat_slot]);
                                peel_shader->set_uniform(finish_loc, finish);
                            }
                            // NEOTKO_REALCOLOR_TAG s251b: brillo anisótropo escalado por el material.
                            // Un PLA mate casi lo apaga (aniso_mul 0.25) y un silk lo dispara (1.80),
                            // que es exactamente la diferencia que se ve girando dos bobinas bajo la
                            // misma lámpara. Los otros dos componentes (nitidez y confianza mínima)
                            // son globales y se re-mandan sin cambios: el coste es un glUniform3fv
                            // más por sub-draw, del mismo orden que los cuatro que ya había.
                            if (aniso_loc != -1) {
                                const int mat_slot = std::min((int)sub_draw_path.extruder_id, 3);
                                peel_shader->set_uniform(aniso_loc, std::array<float, 3>{
                                    m_realcolor_tuning.aniso_strength * m_realcolor_materials.finish[mat_slot][2],
                                    m_realcolor_tuning.aniso_sharpness,
                                    m_realcolor_tuning.aniso_min_conf });
                            }
                            glsafe(::glDrawElements(GL_TRIANGLES, (GLsizei)render_path.sizes[i], GL_UNSIGNED_SHORT, (const void*)render_path.offsets[i]));
                        }
                    }

                    glsafe(::glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0));
                    if (normal_id != -1) glsafe(::glDisableVertexAttribArray(normal_id));
                    if (position_id != -1) glsafe(::glDisableVertexAttribArray(position_id));
                    glsafe(::glBindBuffer(GL_ARRAY_BUFFER, 0));
                }
            }
            peel_shader->stop_using();

            // --- accumulate pass: fold this peel into the running Beer-Lambert composite ---
            const int accum_dst = 1 - accum_src;
            glsafe(::glBindFramebuffer(GL_FRAMEBUFFER, m_realcolor_cache.accum_fbo[accum_dst]));
            glsafe(::glViewport(0, 0, sw, sh));
            glsafe(::glDisable(GL_DEPTH_TEST));
            glsafe(::glDisable(GL_BLEND)); // every pixel is written unconditionally, no blending

            accum_shader->start_using();
            accum_shader->set_uniform("u_beer_lambert", true);
            accum_shader->set_uniform("u_flat_alpha", 0.5f); // unused when u_beer_lambert==true
            // NEOTKO_REALCOLOR_TAG s20oct: el modelo de RealView (docs/WIP/REALCOLOR_LESSONS_FROM_REALVIEW.md
            // §7.3). El color de cada filamento para el TD con color, la difusión según el TD (1 = encendida,
            // como RealView) y la última pasada, en la que lo que aún pasa se lo lleva el cordón (§7.4.2).
            for (int t = 0; t < REALCOLOR_MAX_TOOLS; ++t) {
                const ColorRGB& c = m_realcolor_materials.rgb[t];
                accum_shader->set_uniform(("u_material_rgb[" + std::to_string(t) + "]").c_str(), std::array<float, 3>{ c.r(), c.g(), c.b() });
            }
            accum_shader->set_uniform("u_diffusion", 1.0f);
            accum_shader->set_uniform("u_last_pass", pass == n_max - 1);
            // NEOTKO_REALCOLOR_TAG: global TD multiplier, live-tunable (RealColorTuning.td_scale)
            // — scales every material's TD together instead of only touching lighting terms.
            // s166: m_realcolor_materials.td[] is already baked to mm (nominal layer height ×
            // ratio-units td — REVERTED 21-oct-2026: td is plain mm now), so 1.0 is now the
            // physically-grounded default — this is no longer standing in for the missing
            // layer-height conversion (that's how s165 was using it, empirically converging on
            // ~layer_height as the "correct" value, which is exactly the bug this fixes). Left
            // as an artistic ± knob / cheap visual calibration: print a known part, nudge this
            // until the render matches the photo, read off the resulting scale as an
            // approximate TD correction for that specific filament (no real TD meter needed).
            for (int t = 0; t < REALCOLOR_MAX_TOOLS; ++t)
                accum_shader->set_uniform(("u_material_td[" + std::to_string(t) + "]").c_str(), m_realcolor_materials.td[t] * m_realcolor_tuning.td_scale);
            // 7-nov-2026 — medio Kubelka-Munk por canal (REALCOLOR_MODEL_REVIEW_7NOV §1). Por filamento: K/S por
            // canal desde el color de un bloque grueso (×km_force) y S tal que el canal más claro deje pasar el
            // 10 % a través del TD (bisección, como DepthStack::predict_lupa). El shader hace R y T de cada capa.
            accum_shader->set_uniform("u_km_on", m_realcolor_tuning.km_medium);
            for (int t = 0; t < REALCOLOR_MAX_TOOLS; ++t) {
                const ColorRGB& c = m_realcolor_materials.rgb[t];
                const float td = m_realcolor_materials.td[t] * m_realcolor_tuning.td_scale;
                // 10-nov-2026 — la cuenta vive en DepthStack::km_medium (una sola para RealColor y la Depth recipe):
                // S al canal más claro, no a la media.
                const Slic3r::DepthStack::KMMedium kmm = Slic3r::DepthStack::km_medium({ c.r(), c.g(), c.b() }, td, m_realcolor_tuning.km_force);
                const std::array<float, 3> ks = kmm.ks, rinf = kmm.rinf;
                const float S = kmm.S;
                const std::string ix = "[" + std::to_string(t) + "]";
                accum_shader->set_uniform(("u_km_ks" + ix).c_str(), ks);
                accum_shader->set_uniform(("u_km_rinf" + ix).c_str(), rinf);
                accum_shader->set_uniform(("u_km_s" + ix).c_str(), S);
            }

            glsafe(::glActiveTexture(GL_TEXTURE0));
            glsafe(::glBindTexture(GL_TEXTURE_2D, m_realcolor_cache.peel_color_tex[cur]));
            accum_shader->set_uniform("u_peel_color", 0);
            glsafe(::glActiveTexture(GL_TEXTURE1));
            glsafe(::glBindTexture(GL_TEXTURE_2D, m_realcolor_cache.peel_meta_tex[cur]));
            accum_shader->set_uniform("u_peel_meta", 1);
            glsafe(::glActiveTexture(GL_TEXTURE2));
            glsafe(::glBindTexture(GL_TEXTURE_2D, m_realcolor_cache.accum_color_tex[accum_src]));
            accum_shader->set_uniform("u_prev_accum_color", 2);
            glsafe(::glActiveTexture(GL_TEXTURE3));
            glsafe(::glBindTexture(GL_TEXTURE_2D, m_realcolor_cache.accum_transmit_tex[accum_src]));
            accum_shader->set_uniform("u_prev_accum_transmit", 3);

            const int quad_position_id = accum_shader->get_attrib_location("v_position");
            glsafe(::glBindBuffer(GL_ARRAY_BUFFER, m_realcolor_cache.quad_vbo));
            if (quad_position_id != -1) {
                glsafe(::glVertexAttribPointer(quad_position_id, 2, GL_FLOAT, GL_FALSE, 0, nullptr));
                glsafe(::glEnableVertexAttribArray(quad_position_id));
            }
            glsafe(::glDrawArrays(GL_TRIANGLE_STRIP, 0, 4));
            if (quad_position_id != -1) glsafe(::glDisableVertexAttribArray(quad_position_id));
            glsafe(::glBindBuffer(GL_ARRAY_BUFFER, 0));
            accum_shader->stop_using();

            accum_src = accum_dst;
        }

        m_realcolor_cache.accum_write_slot = accum_src;
        m_realcolor_cache.valid = true;
        m_realcolor_cache.fingerprint = fp;
        glsafe(::glFinish()); // solo para que el tiempo del log sea el de la GPU, no el de encolar
        NEOTKO_LOG(REALCOLOR, "render_toolpaths_realcolor: recompute done, accum_write_slot=" << accum_src << " en "
                   << std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - rc_t0).count() << " ms");
    } else {
        NEOTKO_LOG(REALCOLOR, "render_toolpaths_realcolor: using cached composite (fingerprint unchanged)");
    }

    // --- present pass: draw the (fresh or cached) composite into the default framebuffer,
    // depth-tested/written against whatever render_shells() already left there ---
    GLShaderProgram* present_shader = wxGetApp().get_shader("realcolor_present");
    if (present_shader == nullptr) {
        NEOTKO_LOG(REALCOLOR, "render_toolpaths_realcolor: realcolor_present shader not available — falling back to flat render");
        render_toolpaths();
        return;
    }

    // NEOTKO_PHOTOMODE_TAG s253 — aquí había un `0` clavado: el pase final pintaba SIEMPRE en la
    // pantalla en vez de en el destino de quien llama. Mientras el único llamante fue el frame en
    // pantalla daba igual; con un export a FBO propio el fichero saldría vacío y sin ningún error.
    //
    // `rc_caller_fbo` se captura en la PRIMERA parte de esta función — ver la nota larga allí, y
    // sobre todo por qué capturarlo AQUÍ (mi primer intento) congelaba la pantalla entera.
    //
    // Encontrado LEYENDO, antes de escribir el export, y no depurándolo después. Es exactamente el
    // tipo de fallo por el que el usuario pidió instrumentar este camino desde el principio.
    glsafe(::glBindFramebuffer(GL_FRAMEBUFFER, rc_caller_fbo));
    glsafe(::glViewport(0, 0, canvas_width, canvas_height));
    glsafe(::glEnable(GL_DEPTH_TEST));
    glsafe(::glDepthFunc(GL_LESS));
    glsafe(::glDepthMask(GL_TRUE));
    // NEOTKO_REALCOLOR_TAG: blending (not a hard discard) lets the box-filter's coverage alpha
    // (realcolor_present.fs) fade thin/partially-covered toolpath features in smoothly against
    // whatever render_shells()/background is already in the framebuffer, instead of an all-or-
    // nothing cutoff that was hiding sub-pixel-wide ColorStitch/PathBlend geometry.
    glsafe(::glEnable(GL_BLEND));
    glsafe(::glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA));

    present_shader->start_using();
    glsafe(::glActiveTexture(GL_TEXTURE0));
    glsafe(::glBindTexture(GL_TEXTURE_2D, m_realcolor_cache.accum_color_tex[m_realcolor_cache.accum_write_slot]));
    present_shader->set_uniform("u_accum_color", 0);
    glsafe(::glActiveTexture(GL_TEXTURE1));
    glsafe(::glBindTexture(GL_TEXTURE_2D, m_realcolor_cache.peel_meta_tex[0])); // pass 0 = nearest surface
    present_shader->set_uniform("u_peel_meta0", 1);
    glsafe(::glActiveTexture(GL_TEXTURE2));
    glsafe(::glBindTexture(GL_TEXTURE_2D, m_realcolor_cache.peel_depth_tex[0]));
    present_shader->set_uniform("u_peel_depth0", 2);
    // NEOTKO_REALCOLOR_TAG s166 (item 3): SSAO input — pass-0 packed view-space normal.
    glsafe(::glActiveTexture(GL_TEXTURE3));
    glsafe(::glBindTexture(GL_TEXTURE_2D, m_realcolor_cache.peel_normal_tex[0]));
    present_shader->set_uniform("u_peel_normal0", 3);
    // 🚨 NEOTKO_PHOTOMODE_TAG s253 — LOS RADIOS DE PANTALLA SE ESCALAN CON LA RESOLUCIÓN.
    //
    // u_ao_radius y u_sss_radius_px están en PÍXELES del buffer supersampleado. El kernel muestrea
    // a `dir * u_texel_size * u_ao_radius`, o sea a N TÉXELES: al exportar al doble de resolución,
    // esos mismos N téxeles cubren LA MITAD DE MUNDO. La oclusión ambiental se estrecha y el
    // sangrado de color casi desaparece — la foto sale más plana que la pantalla, sin ningún aviso
    // y sin que se note salvo comparando.
    //
    // Es el hermano exacto del bug del G-buffer de s242 (§4.E del plan): *algo que se deriva del
    // tamaño del canvas y cambia de significado al exportar*. La familia entera hay que revisarla
    // una por una, y ésta es la que quedaba.
    //
    // ⚠️ Se escala por ALTO y no por área ni por ancho: son radios lineales, y el alto es el eje
    // que no cambia con la relación de aspecto del encuadre de export.
    // ⚠️ Lo que está en MILÍMETROS no se toca (REALCOLOR_AO_MAX_DELTA_MM, el sesgo del mapa de
    // sombras, el alcance de la sombra de contacto): esos son mundo, no pantalla, y son inmunes.
    // Que el reparto original ya separase unos de otros es buena señal de que estaba bien pensado.
    const float screen_px_scale = (m_realcolor_export && m_realcolor_export_ref_h > 0)
                                ? (float)canvas_height / (float)m_realcolor_export_ref_h
                                : 1.0f;
    present_shader->set_uniform("u_ao_radius", REALCOLOR_AO_RADIUS_PX * screen_px_scale);
    present_shader->set_uniform("u_ao_strength", REALCOLOR_AO_STRENGTH);
    present_shader->set_uniform("u_texel_size", Vec2f(1.0f / (float)(canvas_width * realcolor_supersample()), 1.0f / (float)(canvas_height * realcolor_supersample())));
    // NEOTKO_REALCOLOR_TAG s214 (PBR item 2, 08_PBR_IBL_SSS_PLAN.md): same TD array/scale
    // already fed to accum_shader above, reused here so compute_sss() can scale its blur radius
    // per-pixel by the material's own translucency.
    for (int t = 0; t < REALCOLOR_MAX_TOOLS; ++t)
        present_shader->set_uniform(("u_material_td[" + std::to_string(t) + "]").c_str(), m_realcolor_materials.td[t] * m_realcolor_tuning.td_scale);
    present_shader->set_uniform("u_sss_strength", m_realcolor_tuning.sss_strength);
    present_shader->set_uniform("u_sss_radius_px", m_realcolor_tuning.sss_radius_px * screen_px_scale);
    present_shader->set_uniform("u_sss_reference_td", m_realcolor_tuning.sss_reference_td);
    // NEOTKO_REALCOLOR_TAG s243 (F5 = A7): gradeo de presentación — ver realcolor_present.fs. Va
    // en el present y no en el peel a propósito: no puede realimentar el composite Beer-Lambert.
    present_shader->set_uniform("u_grade_contrast", m_realcolor_tuning.grade_contrast);
    present_shader->set_uniform("u_grade_saturation", m_realcolor_tuning.grade_saturation);
    // NEOTKO_REALCOLOR_TAG s243 (F6): silueta opaca — ver compute_interior() en realcolor_present.fs.
    // 🔑 NEOTKO_PHOTOMODE_TAG s253c — LA SEGUNDA MITAD DEL PROBLEMA DE LOS PUNTITOS.
    //
    // Aunque el ×2 vuelva a difuminar las juntas, sobre un fondo BLANCO PURO cualquier píxel que no
    // quede del todo opaco deja pasar el fondo, y eso se lee como un punto blanco. En el visor no se
    // veía porque el fondo es gris oscuro y esos mismos píxeles se confundían con el sombreado: el
    // fondo claro no crea el defecto, lo DESTAPA.
    //
    // `u_fill_interior` existe exactamente para esto desde s243 ("silueta opaca": sella los huecos
    // INTERIORES y respeta el contorno). En pantalla el usuario lo tiene bajo (0.07) y está bien
    // así: ahí no molesta y mantener transmitancia residual es más honesto para juzgar color. En una
    // foto sobre blanco sí molesta, y la foto es presentación, no medida.
    //
    // Se sube SÓLO durante el export y no se toca el ajuste del usuario. Que el contorno siga
    // respetándose es lo que permite hacerlo sin miedo: no engorda la pieza ni cambia dimensiones —
    // que es justo lo que el usuario descartó cuando se propuso subir el swell para tapar esto.
    present_shader->set_uniform("u_fill_interior",
                                m_realcolor_export ? std::max(m_realcolor_tuning.fill_interior, 1.0f)
                                                   : m_realcolor_tuning.fill_interior);

    // NEOTKO_PHOTOMODE_TAG s253: sombras de contacto — ver compute_contact_shadow() en
    // realcolor_present.fs. Mismo reparto que el AO de dos líneas más arriba: los números viven
    // aquí como constantes de fichero y viajan por uniform; no hay slider en ningún panel.
    //
    // 🔑 VA EN EL PRESENT, NO EN EL PEEL, y eso tiene una consecuencia buena que conviene saber: el
    // present se ejecuta CADA frame aunque el composite esté cacheado (es quien lo pinta), así que
    // la sombra de contacto sigue a la luz al instante sin invalidar la caché. La difusa del peel sí
    // depende de la caché, y por eso la dirección está además en el fingerprint — son dos caminos
    // distintos para el mismo dato y los dos hacen falta.
    {
        const Camera& cam = wxGetApp().plater()->get_camera();
        const Transform3d& proj = cam.get_projection_matrix();
        present_shader->set_uniform("u_proj", proj);

        // 🚨 NEOTKO_PHOTOMODE_TAG s253 — LA INVERSA VA POR .matrix().inverse(), NUNCA POR
        // proj.inverse(), Y ESTA LÍNEA YA COSTÓ UN BUILD.
        //
        // `Transform3d` es `Eigen::Transform<double, 3, Eigen::Affine>` (Point.hpp). Su método
        // .inverse() usa por defecto el modo del propio tipo, o sea que calcula la inversa **afín**:
        // invierte el bloque 3x3 y la traslación, y DA POR HECHO que la última fila es (0,0,0,1).
        //
        // Una matriz de proyección en PERSPECTIVA no cumple eso — su última fila es (0,0,-1,0), que
        // es justo lo que produce la división por w. Guardarla en un Transform3d "cuela" porque es
        // sólo un contenedor 4x4, pero pedirle la inversa devuelve una matriz que no es la inversa
        // de nada. Resultado: la reconstrucción de posición del shader apuntaba a cualquier sitio y
        // la sombra de contacto salía como una banda oscura recta que barría la pieza y giraba con
        // la cámara. En ORTOGRÁFICA no se habría visto (ahí la proyección sí es afín), que es
        // exactamente el tipo de fallo que aparece y desaparece según cómo mires.
        //
        // .matrix() saca la 4x4 cruda y .inverse() sobre ella es la inversa general de verdad.
        const Matrix4d inv_proj = proj.matrix().inverse();
        present_shader->set_uniform("u_inv_proj", inv_proj);

        // La luz PRINCIPAL, pasada a espacio de VISTA: la marcha ocurre en el frustum, no en el
        // mundo. La matriz de vista es rígida, así que su bloque lineal ya es la rotación y sirve
        // de matriz de normales — no hace falta inversa-traspuesta (mismo argumento que
        // photo_dir_to_view()).
        Vec3f key_dir, fill_dir;
        realcolor_light_dirs(key_dir, fill_dir);
        const Vec3d key_world = key_dir.cast<double>().normalized();
        const Vec3d key_view  = cam.get_view_matrix().linear() * key_world;
        present_shader->set_uniform("u_sscs_light_dir_view",  Vec3f(key_view.normalized().cast<float>()));
        // La MISMA luz, en mundo: la puerta por N·L del shader compara contra la normal guardada en
        // peel_normal0, que es de MUNDO. Se mandan las dos en vez de convertir allí porque el shader
        // no tiene la matriz de vista y añadirla sólo para esto sería un uniform más por un cálculo
        // que aquí es una línea.
        present_shader->set_uniform("u_sscs_light_dir_world", Vec3f(key_world.cast<float>()));

        present_shader->set_uniform("u_sscs_strength", REALCOLOR_SSCS_STRENGTH);
        present_shader->set_uniform("u_sscs_length_mm", REALCOLOR_SSCS_LENGTH_MM);
        present_shader->set_uniform("u_sscs_thickness_mm", REALCOLOR_SSCS_THICKNESS_MM);
    }

    const int present_position_id = present_shader->get_attrib_location("v_position");
    glsafe(::glBindBuffer(GL_ARRAY_BUFFER, m_realcolor_cache.quad_vbo));
    if (present_position_id != -1) {
        glsafe(::glVertexAttribPointer(present_position_id, 2, GL_FLOAT, GL_FALSE, 0, nullptr));
        glsafe(::glEnableVertexAttribArray(present_position_id));
    }
    glsafe(::glDrawArrays(GL_TRIANGLE_STRIP, 0, 4));
    if (present_position_id != -1) glsafe(::glDisableVertexAttribArray(present_position_id));
    glsafe(::glBindBuffer(GL_ARRAY_BUFFER, 0));
    present_shader->stop_using();

    glsafe(::glActiveTexture(GL_TEXTURE0));
}

// NEOTKO_REALCOLOR_TAG s166 (item 4): single-buffered G-buffer FBO for the shells AO kernel —
// see ShellsAOCache (GCodeViewer.hpp) and 03_DEPTH_PEELING_RENDER.md's sibling
// ensure_realcolor_fbos() for the shared make_attachment idiom (not reused directly — that
// lambda is local to render_toolpaths_realcolor's translation unit scope, cheap enough to
// duplicate here rather than hoist to a shared helper for one extra caller).
bool GCodeViewer::ensure_shells_ao_fbo(int w, int h)
{
    if (w <= 0 || h <= 0)
        return false;

    if (m_shells_ao_cache.gl_objects_created() && m_shells_ao_cache.tex_w == w && m_shells_ao_cache.tex_h == h)
        return true;

    destroy_shells_ao_fbo();

    glsafe(::glGenFramebuffers(1, &m_shells_ao_cache.fbo));
    glsafe(::glBindFramebuffer(GL_FRAMEBUFFER, m_shells_ao_cache.fbo));

    glsafe(::glGenTextures(1, &m_shells_ao_cache.gbuffer_tex));
    glsafe(::glBindTexture(GL_TEXTURE_2D, m_shells_ao_cache.gbuffer_tex));
    glsafe(::glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST));
    glsafe(::glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST));
    glsafe(::glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE));
    glsafe(::glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE));
    glsafe(::glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, w, h, 0, GL_RGBA, GL_FLOAT, nullptr));
    glsafe(::glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_shells_ao_cache.gbuffer_tex, 0));

    glsafe(::glGenTextures(1, &m_shells_ao_cache.depth_tex));
    glsafe(::glBindTexture(GL_TEXTURE_2D, m_shells_ao_cache.depth_tex));
    glsafe(::glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST));
    glsafe(::glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST));
    glsafe(::glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, w, h, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr));
    glsafe(::glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, m_shells_ao_cache.depth_tex, 0));

    const GLenum one_draw_buf[1] = { GL_COLOR_ATTACHMENT0 };
    glsafe(::glDrawBuffers(1, one_draw_buf));

    const GLenum status = ::glCheckFramebufferStatus(GL_FRAMEBUFFER);
    glsafe(::glBindFramebuffer(GL_FRAMEBUFFER, 0));
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        BOOST_LOG_TRIVIAL(error) << "GCodeViewer::ensure_shells_ao_fbo: incomplete, status=0x" << std::hex << status << std::dec;
        destroy_shells_ao_fbo();
        return false;
    }

    m_shells_ao_cache.tex_w = w;
    m_shells_ao_cache.tex_h = h;
    return true;
}

void GCodeViewer::destroy_shells_ao_fbo()
{
    if (m_shells_ao_cache.gbuffer_tex) glsafe(::glDeleteTextures(1, &m_shells_ao_cache.gbuffer_tex));
    if (m_shells_ao_cache.depth_tex)   glsafe(::glDeleteTextures(1, &m_shells_ao_cache.depth_tex));
    if (m_shells_ao_cache.fbo)         glsafe(::glDeleteFramebuffers(1, &m_shells_ao_cache.fbo));
    m_shells_ao_cache = ShellsAOCache{};
}

// NEOTKO_SHADOW_TAG s229 (Fase 2): depth-only FBO for the directional shadow map. Structurally the
// same as ensure_shells_ao_fbo above minus the color attachment — glDrawBuffer(GL_NONE) plus a
// depth-only attachment is a complete framebuffer, and this codebase already proved (s166) that a
// GL_DEPTH_COMPONENT24 *texture* attachment works on the legacy Mac profile.
// GL_TEXTURE_COMPARE_MODE is left at its GL_NONE default on purpose: shells_lit.fs samples this as
// an ordinary texture and compares by hand, so the 110 variant needs neither sampler2DShadow nor
// ARB_shadow (see that shader's own note).
bool GCodeViewer::ensure_shadow_map_fbo(int res)
{
    if (res <= 0)
        return false;

    if (m_shadow_map_cache.gl_objects_created() && m_shadow_map_cache.res == res)
        return true;

    destroy_shadow_map_fbo();

    glsafe(::glGenFramebuffers(1, &m_shadow_map_cache.fbo));
    glsafe(::glBindFramebuffer(GL_FRAMEBUFFER, m_shadow_map_cache.fbo));

    glsafe(::glGenTextures(1, &m_shadow_map_cache.depth_tex));
    glsafe(::glBindTexture(GL_TEXTURE_2D, m_shadow_map_cache.depth_tex));
    // GL_NEAREST: the 3x3 PCF in shells_lit.fs does the softening. GL_LINEAR here would blend raw
    // depth values, which is meaningless for a manual comparison.
    glsafe(::glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST));
    glsafe(::glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST));
    // CLAMP_TO_EDGE + the explicit uv range check in the shader: a fragment outside the light
    // frustum must read as LIT, never as shadowed.
    glsafe(::glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE));
    glsafe(::glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE));
    glsafe(::glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, res, res, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr));
    glsafe(::glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, m_shadow_map_cache.depth_tex, 0));

    glsafe(::glDrawBuffer(GL_NONE));
    glsafe(::glReadBuffer(GL_NONE));

    const GLenum status = ::glCheckFramebufferStatus(GL_FRAMEBUFFER);
    glsafe(::glBindFramebuffer(GL_FRAMEBUFFER, 0));
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        BOOST_LOG_TRIVIAL(error) << "GCodeViewer::ensure_shadow_map_fbo: incomplete, status=0x" << std::hex << status << std::dec;
        NeoDebug::write(NeoDebug::REALCOLOR, std::string("ensure_shadow_map_fbo(") + std::to_string(res) + "): INCOMPLETE status=" + std::to_string((int)status));
        destroy_shadow_map_fbo();
        return false;
    }

    m_shadow_map_cache.res = res;
    NeoDebug::write(NeoDebug::REALCOLOR, std::string("ensure_shadow_map_fbo(") + std::to_string(res) + "): ok");
    return true;
}

void GCodeViewer::destroy_shadow_map_fbo()
{
    if (m_shadow_map_cache.depth_tex) glsafe(::glDeleteTextures(1, &m_shadow_map_cache.depth_tex));
    if (m_shadow_map_cache.fbo)       glsafe(::glDeleteFramebuffers(1, &m_shadow_map_cache.fbo));
    m_shadow_map_cache = ShadowMapCache{};
}

// NEOTKO_SHADOW_TAG s229 (Fase 2): render the scene depth-only from the light, into the shadow map.
//
// Regenerated EVERY frame on purpose. Caching on "did the geometry move" would be a real win (the
// map is camera-independent, so orbiting alone never invalidates it) but a stale shadow after a
// missed invalidation is a far worse bug than one extra depth-only draw — and the user already
// accepted the SSAO's cost. Noted as a future optimization in the study, not done here.
bool GCodeViewer::render_shadow_map(GLVolumeCollection& volumes,
                                    const std::function<bool(const GLVolume&)>& filter, bool partly_inside_enable,
                                    const Vec3d* light_dir_world_override)
{
    GLShaderProgram* depth_shader = wxGetApp().get_shader("shadow_depth");
    if (depth_shader == nullptr)
        return false;

    // Capture the caller's framebuffer BEFORE ensure_shadow_map_fbo(), not after: on the frame that
    // actually creates the FBO, ensure_*() leaves GL_FRAMEBUFFER bound to 0 (it does its own
    // completeness check and unbinds), so reading the binding afterwards would restore 0 instead of
    // whatever the caller had — exactly the class of bug s228 hit in render_volumes_lit.
    GLint caller_fbo = 0;
    glsafe(::glGetIntegerv(GL_FRAMEBUFFER_BINDING, &caller_fbo));
    // 🚨 NEOTKO_PHOTOMODE_TAG s253e — Y EL VIEWPORT TAMBIÉN, QUE NO SE RESTAURABA.
    //
    // Esta función pone el viewport al tamaño del MAPA (2048², o 4096/8192 en modo foto) para
    // dibujar la pasada de profundidad, y hasta hoy se iba sin devolverlo. No explotaba porque sus
    // dos llamantes ponían el suyo en la línea siguiente — o sea que estaba tapado por casualidad,
    // no por diseño.
    //
    // Con el export de Prepare eso deja de ser inocente: si algún camino dibuja después de esto sin
    // fijar su propio viewport, lo hace dentro de un recuadro de 2048×2048 en la esquina inferior
    // izquierda de un buffer de 5120×2880. Y "el contenido sale en una esquina y el resto se queda
    // con el color de limpieza" es EXACTAMENTE el síntoma con el que se aparcó ese export en s242,
    // cuya causa quedó sin encontrar.
    //
    // No afirmo que sea la causa —el camino tiene más sitios donde mirar y por eso va instrumentado—
    // pero es un defecto real, encaja con el síntoma, y una función que cambia estado global tiene
    // que devolverlo. Se arregla porque está mal, no porque sea la culpable.
    GLint caller_viewport[4] = { 0, 0, 0, 0 };
    glsafe(::glGetIntegerv(GL_VIEWPORT, caller_viewport));

    // NEOTKO_PHOTOMODE_TAG s242 (F2.5): photo_shadow_map_res() returns SHADOW_MAP_RES verbatim
    // outside Photo Mode. ensure_shadow_map_fbo() already reallocates when the size changes.
    if (!ensure_shadow_map_fbo(photo_shadow_map_res()))
        return false;

    // --- world bounding box of everything that could cast. Deliberately every volume in the
    // collection, ignoring `filter`/`type`: a superset can only ever make the light frustum larger,
    // never drop a caster. Same "never under-cover the occluders" reasoning as the G-buffer pass
    // using ERenderType::All.
    BoundingBoxf3 bbox;
    for (const GLVolume* v : volumes.volumes) {
        if (v == nullptr || v->is_modifier)
            continue;
        bbox.merge(v->transformed_bounding_box());
    }
    if (!bbox.defined || bbox.size().norm() < EPSILON)
        return false;
    bbox.offset(SHADOW_FIT_MARGIN_MM);

    // NEOTKO_PHOTOMODE_TAG s242: photo_key_dir_world() returns SHADOW_LIGHT_WORLD_DIR verbatim
    // while Photo Mode is off, so this is the same frustum it always was.
// NEOTKO_PHOTOMODE_TAG s253d: SE RESUELVE AQUÍ ARRIBA, antes del ajuste del frustum, porque
// ese ajuste necesita saber hacia dónde cae la sombra. Estaba declarada más abajo (sólo hacía
// falta para la cámara de la luz) y al añadir la extensión para el export me la encontré sin
// declarar. Un recordatorio barato: cuando dos cálculos dependen del mismo dato, el dato sube.
    // NEOTKO_PHOTOMODE_TAG s253: el override manda cuando lo hay — ver la declaración en el .hpp.
    //
    // ⚠️ Con un `if` y no con un ternario: `.normalized()` de Eigen no devuelve un Vec3d, devuelve
    // una expresión perezosa, y el otro brazo sí es un Vec3d con flags distintos (DontAlign). El
    // ternario intenta unificar los dos tipos, puede convertir en ambas direcciones, y el
    // compilador lo declara ambiguo. Es una trampa clásica de Eigen: cualquier ternario que mezcle
    // una expresión de Eigen con un tipo concreto necesita construir el tipo a mano en los dos
    // brazos, o directamente no ser un ternario.
    Vec3d light_dir = photo_key_dir_world();
    if (light_dir_world_override != nullptr)
        light_dir = light_dir_world_override->normalized();

    // NEOTKO_PHOTOMODE_TAG s242 — grow the frustum to cover where the shadow LANDS, not just where
    // the casters are.
    //
    // The 5 mm margin above is sized for the objects themselves. That was fine while the only
    // receiver was the bed, which is not a shadow receiver at all (it gets the separate planar
    // pass instead) — nothing sampled the map outside the objects' own footprint. The cyclorama
    // changes that: it is a real receiver spanning several times the bed, and a shadow whose
    // ground contact falls outside the map does not fade out, it is CUT OFF mid-shadow, because
    // photo_stage.fs returns "lit" for any uv outside [0,1].
    //
    // The needed reach is height / tan(elevation): a low key throws a long shadow. Deliberately
    // NOT sized to the cyclorama (3x the bed) — the frustum is the map's denominator, so padding
    // it to the whole floor would trade a clipped shadow for a blocky one. This grows it by what
    // the geometry actually demands and no more, capped so a near-horizontal light cannot ask for
    // a kilometre.
    // NEOTKO_PHOTOMODE_TAG s253d: **y también al exportar desde RealColor**, por el mismo motivo
    // exacto. El export dibuja un cazador de sombras (un suelo invisible que sólo recoge la sombra
    // en el alfa), o sea que hay un RECEPTOR fuera de la silueta de la pieza — igual que el
    // ciclorama. Sin extender el frustum, la sombra que cae al lado del objeto queda FUERA del mapa
    // y photo_stage.fs devuelve "iluminado" para todo lo de fuera: la sombra no se degrada, se
    // CORTA en seco a media mancha.
    //
    // Con la pieza de prueba del usuario no se habría notado (3.5 mm de alto y luz a 48° = 3.1 mm
    // de alcance, dentro del margen fijo de 5 mm). Con una pieza alta o una luz rasante, sí.
    if (photo_mode_hides_bed() || m_realcolor_export) {
        // La MISMA dirección que se acaba de usar para orientar el frustum, no otra: si el
        // alcance se calculara con una luz distinta de la que proyecta, la extensión iría hacia
        // donde la sombra no va. `light_dir` ya tiene el override aplicado unas líneas más arriba.
        const Vec3d ld = light_dir;
        const double height = std::max(bbox.max.z(), 0.0);
        // tan(elev) via the horizontal/vertical split of the (unit) light vector.
        const double horiz = std::hypot(ld.x(), ld.y());
        const double vert  = std::max(ld.z(), 1e-3);
        const double reach = std::clamp(height * horiz / vert, 0.0, 4.0 * bbox.size().norm() + 100.0);

        // Extend along the shadow's ground direction only — that is where it goes — plus a little
        // sideways for the penumbra of the PCF kernel.
        const Vec3d ground_dir = (horiz > 1e-6) ? Vec3d(-ld.x() / horiz, -ld.y() / horiz, 0.0) : Vec3d::Zero();
        BoundingBoxf3 shadow_bbox = bbox;
        shadow_bbox.merge(Vec3d(bbox.min.x(), bbox.min.y(), 0.0) + ground_dir * reach);
        shadow_bbox.merge(Vec3d(bbox.max.x(), bbox.max.y(), 0.0) + ground_dir * reach);
        // The floor plane itself must be inside the frustum or the contact point clips away.
        shadow_bbox.merge(Vec3d(bbox.min.x(), bbox.min.y(), 0.0));
        shadow_bbox.merge(Vec3d(bbox.max.x(), bbox.max.y(), 0.0));
        shadow_bbox.offset(SHADOW_FIT_MARGIN_MM);
        bbox = shadow_bbox;
    }

    // --- light "camera": right-handed look-at mirroring Camera::look_at (Camera.cpp) so the depth
    // convention matches the rest of the project. Because the projection is orthographic, the eye's
    // distance along the light axis is irrelevant — near/far are derived from the transformed bbox
    // below, so any position outside the scene works.
    const Vec3d center = bbox.center();
    const double radius = 0.5 * bbox.size().norm();
    const Vec3d eye = center + light_dir * (2.0 * radius);
    // LIGHT_TOP_DIR sits ~40 deg off world Z, so UnitZ is a safe up vector; the guard is only for
    // the day someone re-aims the light straight down.
    // NEOTKO_PHOTOMODE_TAG s242: "the day someone re-aims the light" is now every day — the
    // Softbox Top preset alone sits at 78 deg elevation, and the sphere widget goes to 90. The
    // guard stopped being theoretical, which is exactly why it was worth keeping.
    const Vec3d up = (std::abs(light_dir.dot(Vec3d::UnitZ())) > 0.99) ? Vec3d::UnitY() : Vec3d::UnitZ();

    const Vec3d unit_z = (eye - center).normalized();
    const Vec3d unit_x = up.cross(unit_z).normalized();
    const Vec3d unit_y = unit_z.cross(unit_x).normalized();

    Transform3d light_view = Transform3d::Identity();
    light_view.matrix().row(0) << unit_x.x(), unit_x.y(), unit_x.z(), -unit_x.dot(eye);
    light_view.matrix().row(1) << unit_y.x(), unit_y.y(), unit_y.z(), -unit_y.dot(eye);
    light_view.matrix().row(2) << unit_z.x(), unit_z.y(), unit_z.z(), -unit_z.dot(eye);
    light_view.matrix().row(3) << 0.0, 0.0, 0.0, 1.0;

    // --- fit the ortho box to the bbox expressed in light-view space. Seeded from corner 0 rather
    // than from numeric_limits so this file needs no extra <limits> include.
    Vec3d lv_min = light_view * bbox.min;
    Vec3d lv_max = lv_min;
    for (int i = 1; i < 8; ++i) {
        const Vec3d corner(((i & 1) ? bbox.max : bbox.min).x(),
                           ((i & 2) ? bbox.max : bbox.min).y(),
                           ((i & 4) ? bbox.max : bbox.min).z());
        const Vec3d p = light_view * corner;
        lv_min = lv_min.cwiseMin(p);
        lv_max = lv_max.cwiseMax(p);
    }

    const double l = lv_min.x(), r = lv_max.x();
    const double b = lv_min.y(), t = lv_max.y();
    // Camera looks down -Z, so points in front have negative z: the closest corner is lv_max.z.
    const double n = -lv_max.z() - SHADOW_FIT_MARGIN_MM;
    const double f = -lv_min.z() + SHADOW_FIT_MARGIN_MM;
    if (r - l < EPSILON || t - b < EPSILON || f - n < EPSILON) {
        glsafe(::glViewport(caller_viewport[0], caller_viewport[1], caller_viewport[2], caller_viewport[3]));
        return false;
    }

    Transform3d light_proj = Transform3d::Identity();
    light_proj.matrix() << 2.0 / (r - l), 0.0,            0.0,            -(r + l) / (r - l),
                           0.0,           2.0 / (t - b),  0.0,            -(t + b) / (t - b),
                           0.0,           0.0,           -2.0 / (f - n),  -(f + n) / (f - n),
                           0.0,           0.0,            0.0,             1.0;

    // ⚠️ s227 lesson (the Align & Stack projection bug): NEVER build a projection*view product as
    // `Transform3d * Transform3d` — Eigen takes the affine fast path and silently drops the
    // projection's bottom row. Multiply the raw 4x4s instead (same pattern as GLGizmoMeasure.cpp).
    // An orthographic projection IS affine, so the shortcut would happen to be correct here; doing
    // it properly anyway means a future perspective/spot light can't reintroduce that bug.
    m_shadow_light_proj_view = light_proj.matrix() * light_view.matrix();
    // World size of one shadow texel — drives the normal-offset bias in shells_lit.vs. Uses the
    // larger extent so the bias is sized for the coarsest direction.
    // NEOTKO_PHOTOMODE_TAG s242 (F2.5): the CACHE's res, not the SHADOW_MAP_RES constant. They
    // were the same thing until the quality tier could raise the resolution; leaving the constant
    // here would have kept sizing the bias for a 2048 texel while the map was 4096 or 8192, i.e.
    // a bias 2-4x too large — which does not look like a bug, it looks like the shadow detaching
    // from the object (peter-panning). Exactly the kind of thing that survives a review.
    m_shadow_texel_world_mm = (float)(std::max(r - l, t - b) / (double)std::max(m_shadow_map_cache.res, 1));

    // NEOTKO_SHADOWCACHE_TAG 4-nov — ¿cambió algo que afecte a la sombra desde el último dibujo?
    // Entra todo lo que el pase de profundidad usa: la matriz de la luz (ya incluye dirección y
    // encuadre), el FBO/textura y su tamaño, la colección, y por cada pieza que pasa el filtro su
    // puntero, matriz, si está activa y el tamaño de su malla; más z_range y plano de corte.
    // La cámara NO entra. ORCA_NO_SHADOW_CACHE=1 lo desactiva.
    {
        static const bool no_cache = std::getenv("ORCA_NO_SHADOW_CACHE") != nullptr;
        size_t key = 1469598103934665603ull;
        auto mix_bytes = [&key](const void* p, size_t n) {
            const unsigned char* b = static_cast<const unsigned char*>(p);
            for (size_t i = 0; i < n; ++i) { key ^= b[i]; key *= 1099511628211ull; }
        };
        auto mix = [&mix_bytes](const auto& v) { mix_bytes(&v, sizeof(v)); };
        mix_bytes(m_shadow_light_proj_view.data(), sizeof(double) * 16);
        mix(m_shadow_map_cache.fbo); mix(m_shadow_map_cache.depth_tex); mix(m_shadow_map_cache.res);
        const GLVolumeCollection* coll = &volumes; mix(coll);
        mix(partly_inside_enable);
        mix_bytes(volumes.get_z_range().data(), sizeof(float) * 2);
        mix_bytes(volumes.get_clipping_plane().data(), sizeof(double) * 4);
        for (const GLVolume* v : volumes.volumes) {
            if (v == nullptr || (filter && !filter(*v)))
                continue;
            mix(v); mix(v->is_active); mix(v->is_modifier);
            const size_t ic = v->model.indices_count(); mix(ic);
            mix_bytes(v->world_matrix().matrix().data(), sizeof(double) * 16);
        }
        if (!no_cache && key == m_shadow_cache_key && m_shadow_map_cache.gl_objects_created()) {
            glsafe(::glBindFramebuffer(GL_FRAMEBUFFER, caller_fbo));
            glsafe(::glViewport(caller_viewport[0], caller_viewport[1], caller_viewport[2], caller_viewport[3]));
            return true;
        }
        m_shadow_cache_key = key;
    }

    // --- depth-only draw from the light.
    glsafe(::glBindFramebuffer(GL_FRAMEBUFFER, m_shadow_map_cache.fbo));
    glsafe(::glViewport(0, 0, m_shadow_map_cache.res, m_shadow_map_cache.res));
    glsafe(::glClearDepth(1.0));
    glsafe(::glClear(GL_DEPTH_BUFFER_BIT));
    glsafe(::glEnable(GL_DEPTH_TEST));
    glsafe(::glDepthFunc(GL_LESS));
    glsafe(::glDepthMask(GL_TRUE));
    glsafe(::glDisable(GL_BLEND));

    // Two things render() does for the CAMERA pass that must not happen in a depth-only pass:
    //
    // 1. render_sinking_contours() draws with glDepthFunc(GL_ALWAYS) (3DScene.cpp:1019-1031), which
    //    would stamp garbage depth into the map and produce phantom shadows.
    // 2. A `selected` volume goes through GLVolume::render_with_outline() instead of render()
    //    (3DScene.cpp:1005-1008). That function generates AND destroys a canvas-sized FBO + depth
    //    texture on the spot, re-renders the mesh into it, and sets is_outline/depth_tex uniforms —
    //    all of it pure waste here (we only need depth), and its scratch FBO is canvas-sized while
    //    our viewport is SHADOW_MAP_RES², so it would also render at the wrong scale. Clearing the
    //    `selected` bits for the duration routes every volume through the plain render() path.
    //    Safe because the only other things `selected` affects inside render() are set_render_color()
    //    (colour is irrelevant to a depth pass) and the Opaque draw ORDER (irrelevant too).
    //
    // Both are restored immediately after the draw.
    const bool saved_sinking_contours = volumes.is_show_sinking_contours();
    volumes.set_show_sinking_contours(false);
    std::vector<unsigned char> saved_selected(volumes.volumes.size(), 0);
    for (size_t i = 0; i < volumes.volumes.size(); ++i) {
        GLVolume* v = volumes.volumes[i];
        if (v == nullptr)
            continue;
        saved_selected[i] = v->selected ? 1 : 0;
        v->selected = false;
    }

    depth_shader->start_using();
    // The whole reason no engine change is needed: render() takes view/projection as parameters, so
    // handing it the light's matrices makes every volume land in light clip space. ERenderType::All
    // for the same superset reasoning as the bbox above — a caster must never be missing from the map
    // just because it happens to be transparent in the camera pass.
    static const bool nk_no_shared = std::getenv("ORCA_NO_SHAREDVERTS") != nullptr; // NEOTKO_SHAREDVERTS_TAG 4-nov
    GLModel::s_prefer_shared = !nk_no_shared;
    volumes.render(GLVolumeCollection::ERenderType::All, false, light_view, light_proj,
                   { m_shadow_map_cache.res, m_shadow_map_cache.res }, filter, partly_inside_enable);
    GLModel::s_prefer_shared = false; // NEOTKO_SHAREDVERTS_TAG 4-nov
    depth_shader->stop_using();

    volumes.set_show_sinking_contours(saved_sinking_contours);
    for (size_t i = 0; i < volumes.volumes.size(); ++i) {
        GLVolume* v = volumes.volumes[i];
        if (v != nullptr)
            v->selected = saved_selected[i] != 0;
    }

    glsafe(::glBindFramebuffer(GL_FRAMEBUFFER, caller_fbo));
    // s253e: y el viewport, ver arriba.
    glsafe(::glViewport(caller_viewport[0], caller_viewport[1], caller_viewport[2], caller_viewport[3]));
    return true;
}

void GCodeViewer::render_shells(int canvas_width, int canvas_height)
{
    //BBS: add shell previewing logic
    if ((!m_shells.previewing && !m_shells.visible) || m_shells.volumes.empty())
        //if (!m_shells.visible || m_shells.volumes.empty())
        return;

    const Camera& camera = wxGetApp().plater()->get_camera();

    // NEOTKO_REALCOLOR_TAG s166 (item 4), promoted to LibreMode s227: Phong+fresnel+SSAO(+shadow)
    // path — see 07_LIGHTING_SSAO_SHELLS_PLAN.md item 4.4: this function runs for EVERY EViewType,
    // not just RealColor, so its default look must not change without the user confirming it
    // visually first. Gated on app_config "neotko_libre_mode" (real user feature, not a NeoDebug
    // channel — see docs/LIBREMODE.md §5). Falls through to the original plain gouraud_light path
    // below on any missing shader/FBO.
    if (lit_render_on() && render_shells_lit(canvas_width, canvas_height, camera))   // NEOTKO_LITRENDER_TAG
        return;

    GLShaderProgram* shader = wxGetApp().get_shader("gouraud_light");
    if (shader == nullptr)
        return;

    glsafe(::glDepthMask(GL_FALSE));

    shader->start_using();
    shader->set_uniform("emission_factor", 0.1f);
    shader->set_uniform("z_far", camera.get_far_z());
    shader->set_uniform("z_near", camera.get_near_z());
    m_shells.volumes.render(GLVolumeCollection::ERenderType::Transparent, false, camera.get_view_matrix(), camera.get_projection_matrix(), {canvas_width, canvas_height});
    shader->set_uniform("emission_factor", 0.0f);
    shader->stop_using();

    glsafe(::glDepthMask(GL_TRUE));
}

// NEOTKO_REALCOLOR_TAG s166 (item 4): Phong+fresnel+SSAO shells path. Two passes over
// m_shells.volumes: (1) an opaque normal+eye_z G-buffer into m_shells_ao_cache, used only for
// AO; (2) the real lit draw into the caller's framebuffer, sampling that G-buffer per-fragment.
// Returns false (caller falls back to gouraud_light) if a shader failed to load or the FBO came
// back incomplete — see ensure_shells_ao_fbo's own fallback note on the untested-in-the-wild
// MRT-adjacent GL path.
bool GCodeViewer::render_shells_lit(int canvas_width, int canvas_height, const Camera& camera)
{
    return render_volumes_lit(m_shells.volumes, GLVolumeCollection::ERenderType::Transparent, /*depth_mask*/false, /*with_shadow*/true,
                               canvas_width, canvas_height, camera);
}

// NEOTKO_REALCOLOR_TAG s166 (item 4), promoted to LibreMode s228: Phong+fresnel+SSAO(+shadow)
// pipeline generalized over an arbitrary GLVolumeCollection/ERenderType/filter — originally
// hardcoded to m_shells.volumes+Transparent for the Preview shells path (render_shells_lit above
// is now a thin wrapper over this), now also reused by GLCanvas3D::_render_objects() against the
// Prepare tab's m_volumes. Passes over `volumes`: (0) NEOTKO_SHADOW_TAG s229 — a depth-only draw
// from the light filling the directional shadow map (off-screen, never into the frame);
// (1) an opaque normal+eye_z G-buffer into m_shells_ao_cache, used both for AO and for the
// screen-space contact-shadow march; (2) the real lit draw into the caller's framebuffer, sampling
// both of those per-fragment; (3) optionally the legacy flattened-to-bed contact shadow. Returns
// false (caller falls back to its normal shader) if a shader failed to load or the FBO came back
// incomplete — see ensure_shells_ao_fbo's own fallback note on the untested-in-the-wild
// MRT-adjacent GL path. Pass 0 failing is NOT fatal: it only clears u_shadow_enabled, leaving the
// AO + contact-shadow look intact.
bool GCodeViewer::render_volumes_lit(GLVolumeCollection& volumes, GLVolumeCollection::ERenderType type, bool depth_mask, bool with_shadow,
                                      int canvas_width, int canvas_height, const Camera& camera,
                                      const std::function<bool(const GLVolume&)>& filter, bool partly_inside_enable)
{
    GLShaderProgram* gbuf_shader = wxGetApp().get_shader("shells_gbuffer");
    GLShaderProgram* lit_shader  = wxGetApp().get_shader("shells_lit");
    if (gbuf_shader == nullptr || lit_shader == nullptr) {
        NeoDebug::write(NeoDebug::REALCOLOR, std::string("render_volumes_lit: shader missing (gbuf=") + (gbuf_shader ? "ok" : "NULL") + " lit=" + (lit_shader ? "ok" : "NULL") + ") -> false");
        return false;
    }
    if (!ensure_shells_ao_fbo(canvas_width, canvas_height)) {
        NeoDebug::write(NeoDebug::REALCOLOR, std::string("render_volumes_lit: ensure_shells_ao_fbo(") + std::to_string(canvas_width) + "x" + std::to_string(canvas_height) + ") failed -> false");
        return false;
    }

    // NEOTKO_LIBREMODE_TAG s228: capture whatever framebuffer the caller had bound BEFORE we
    // hijack it for pass 1's off-screen G-buffer, and restore THAT (not a hardcoded 0) for pass
    // 2/shadow. render_shells_lit's Preview caller happens to run against the default FB (0), but
    // GLCanvas3D's Prepare-tab canvas composites into its own FBO (MSAA/selection overlay) — the
    // previous hardcoded `glBindFramebuffer(GL_FRAMEBUFFER, 0)` painted pass 2 into the wrong
    // target there, corrupting the rest of the frame (selection tint, top-face artifacts).
    GLint caller_fbo = 0;
    glsafe(::glGetIntegerv(GL_FRAMEBUFFER_BINDING, &caller_fbo));

    // --- pass 0 (NEOTKO_SHADOW_TAG s229, Fase 2): real directional shadow map, rendered from the
    // light. Runs for BOTH callers, unconditionally — unlike the planar `with_shadow` pass below it
    // has no bed-ordering constraint, because it doesn't draw into the frame at all: it only fills an
    // off-screen depth texture that pass 2 samples. A false return is not an error, just "no cast
    // shadow this frame" (u_shadow_enabled=false); AO and SSCS still apply.
    const bool shadow_map_ok = render_shadow_map(volumes, filter, partly_inside_enable);
    // NEOTKO_PHOTOMODE_TAG s242: published for the cyclorama, which samples this same map later in
    // the frame from GLCanvas3D — see get_shadow_map_handle(). Written on every path, including
    // failure, so it can never report a stale success.
    m_shadow_map_valid_this_frame = shadow_map_ok;

    // --- pass 1: normal+eye_z G-buffer, single opaque z-tested pass, own depth buffer.
    // ERenderType::All (not `type`) — GLVolumeCollection::render() force-enables
    // GL_BLEND with GL_SRC_ALPHA for ERenderType::Transparent (see 3DScene.cpp), which would
    // corrupt this pass: out_gbuffer.a carries eye_z in real mm, not a [0,1] alpha, so hardware
    // blending against it would produce garbage. All also covers every volume the pass-2
    // draw will actually show (superset, never under-covers occluders).
    glsafe(::glBindFramebuffer(GL_FRAMEBUFFER, m_shells_ao_cache.fbo));
    glsafe(::glViewport(0, 0, canvas_width, canvas_height));
    glsafe(::glClearColor(0.5f, 0.5f, 0.5f, -1.0f)); // a=-1 sentinel "no geometry", see shells_gbuffer.fs
    glsafe(::glClearDepth(1.0));
    glsafe(::glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT));
    glsafe(::glEnable(GL_DEPTH_TEST));
    glsafe(::glDepthFunc(GL_LESS));
    glsafe(::glDepthMask(GL_TRUE));
    glsafe(::glDisable(GL_BLEND));

    gbuf_shader->start_using();
    static const bool nk_no_shared = std::getenv("ORCA_NO_SHAREDVERTS") != nullptr; // NEOTKO_SHAREDVERTS_TAG 4-nov
    GLModel::s_prefer_shared = !nk_no_shared;
    gbuf_shader->set_uniform("u_derived_normal", !nk_no_shared);
    volumes.render(GLVolumeCollection::ERenderType::All, false, camera.get_view_matrix(), camera.get_projection_matrix(), {canvas_width, canvas_height}, filter, partly_inside_enable);
    gbuf_shader->set_uniform("u_derived_normal", false);
    GLModel::s_prefer_shared = false; // NEOTKO_SHAREDVERTS_TAG 4-nov
    gbuf_shader->stop_using();

    // --- pass 2: lit draw into the real framebuffer, same ERenderType/filter/params the caller's
    // normal shader path would have used (visual parity — this shouldn't newly show/hide anything
    // relative to today, only change shading). depth_mask is caller-controlled: Preview shells
    // never write depth (they're a translucent overlay under the toolpath); Prepare-tab solid
    // objects do, like the plain "gouraud" path they replace.
    glsafe(::glBindFramebuffer(GL_FRAMEBUFFER, caller_fbo));
    glsafe(::glViewport(0, 0, canvas_width, canvas_height));
    glsafe(::glEnable(GL_DEPTH_TEST));
    glsafe(::glDepthFunc(GL_LESS));
    glsafe(::glDepthMask(depth_mask ? GL_TRUE : GL_FALSE));

    lit_shader->start_using();
    lit_shader->set_uniform("emission_factor", 0.1f);
    // NEOTKO_NEOSTROKE_TAG s337 — el recorte en Z de las piezas, como en gouraud (ver shells_lit.fs).
    lit_shader->set_uniform("u_z_range", Vec2f(volumes.get_z_range()[0], volumes.get_z_range()[1]));
    // NEOTKO_PHOTOMODE_TAG s242: every lighting constant shells_lit.vs used to hold as a #define
    // is now a uniform. Sent once per pass, not per volume — the lights are a property of the
    // frame. With Photo Mode off this pushes the original values, which is the whole "off ==
    // bit-identical" contract.
    photo_set_light_uniforms(lit_shader, camera);

    // NEOTKO_PHOTOMODE_TAG s242 (F5): environment probe. Baked lazily and only re-baked when the
    // lights actually change (fingerprint compare inside), so orbiting the camera costs nothing.
    // A failed bake is not an error — the shader falls back to the flat hemisphere ambient.
    {
        const PhotoModeState& pm = photo_mode();
        const bool env_on = pm.active && pm.env_enabled && ensure_photo_env_textures();
        lit_shader->set_uniform("u_env_enabled", env_on);
        if (env_on) {
            // GL_TEXTURE7/8 — above the units render_with_outline() and the env-map path touch,
            // and above the G-buffer (5) and shadow map (6). Same reasoning as s228's move to
            // unit 5: anything at 0 gets stomped mid-loop.
            glsafe(::glActiveTexture(GL_TEXTURE7));
            glsafe(::glBindTexture(GL_TEXTURE_2D, m_photo_env.mirror_tex));
            lit_shader->set_uniform("u_env_mirror", 7);
            glsafe(::glActiveTexture(GL_TEXTURE8));
            glsafe(::glBindTexture(GL_TEXTURE_2D, m_photo_env.irradiance_tex));
            lit_shader->set_uniform("u_env_irradiance", 8);
            glsafe(::glActiveTexture(GL_TEXTURE0));
            lit_shader->set_uniform("u_env_intensity", std::clamp(pm.env_intensity, 0.0f, 2.0f));
            lit_shader->set_uniform("u_env_rotation", float(pm.env_rotation_deg * M_PI / 180.0));
            // WORLD position of the eye, for the reflection vector. Verified, not assumed:
            // v_world_pos/v_world_normal in shells_lit.vs come from volume_world_matrix, so both
            // sides of `u_camera_pos_world - v_world_pos` really are in world space. Mixing an
            // eye-space position in here is exactly what would make the reflection skate across
            // the surface while orbiting.
            lit_shader->set_uniform("u_camera_pos_world", Vec3f(camera.get_position().cast<float>()));
        }
    }
    // NEOTKO_LIBREMODE_TAG s228: GL_TEXTURE5, NOT GL_TEXTURE0 — GLVolume::render_with_outline()
    // (selected-volume silhouette pass, 3DScene.cpp) and the environment-map reflection path both
    // rebind unit 0 mid-loop inside volumes.render() below, per-volume, with no notion of our
    // u_gbuffer texture. Sampling from a unit neither of them touches means the selected/env-map
    // case no longer needs to be special-cased/skipped by the caller (see GLCanvas3D.cpp history).
    glsafe(::glActiveTexture(GL_TEXTURE5));
    glsafe(::glBindTexture(GL_TEXTURE_2D, m_shells_ao_cache.gbuffer_tex));
    lit_shader->set_uniform("u_gbuffer", 5);
    lit_shader->set_uniform("u_viewport", Vec2f((float)canvas_width, (float)canvas_height));
    // NEOTKO_SMOOTHNORMALS_TAG s229: every SHELLS_*/SHADOW_* constant below can be overridden live
    // by the Shading Tuning panel (ORCA_DEBUG_SHADING), because with LibreMode on THIS is the
    // shader that draws the user's objects - gouraud never runs. While override_libre is false the
    // original constants are used and the render is unchanged.
    const ShadingTuning& st = shading_tuning();
    lit_shader->set_uniform("u_shading_isolate", st.libre_isolate);
    lit_shader->set_uniform("u_ao_radius", st.override_libre ? st.ao_radius_px : SHELLS_AO_RADIUS_PX);
    lit_shader->set_uniform("u_ao_strength", st.override_libre ? st.ao_strength : SHELLS_AO_STRENGTH);
    lit_shader->set_uniform("u_ao_bias_mm", st.override_libre ? st.ao_bias_mm : SHELLS_AO_BIAS_MM);

    // NEOTKO_SHADOW_TAG s229 (Fase 1): screen-space contact shadows. No texture of their own — the
    // march reuses the very G-buffer bound above on GL_TEXTURE5.
    lit_shader->set_uniform("u_sscs_length_mm", st.override_libre ? st.sscs_length_mm : SHELLS_SSCS_LENGTH_MM);
    lit_shader->set_uniform("u_sscs_thickness_mm", st.override_libre ? st.sscs_thickness_mm : SHELLS_SSCS_THICKNESS_MM);
    lit_shader->set_uniform("u_sscs_strength", st.override_libre ? st.sscs_strength : SHELLS_SSCS_STRENGTH);

    // NEOTKO_SHADOW_TAG s229 (Fase 2): shadow map on GL_TEXTURE6 — like the G-buffer's unit 5, a unit
    // neither render_with_outline() nor the environment-map path touches mid-loop (see the note on
    // GL_TEXTURE5 above; that lesson from s228 applies identically here).
    glsafe(::glActiveTexture(GL_TEXTURE6));
    // Bind something valid even when the map failed: the shader guards every sample behind
    // u_shadow_enabled, but leaving a sampler pointing at texture 0 is undefined behaviour territory
    // on some drivers, so point it at the G-buffer (never read in that branch) instead.
    glsafe(::glBindTexture(GL_TEXTURE_2D, shadow_map_ok ? m_shadow_map_cache.depth_tex : m_shells_ao_cache.gbuffer_tex));
    lit_shader->set_uniform("u_shadow_map", 6);
    lit_shader->set_uniform("u_shadow_enabled", shadow_map_ok);
    if (shadow_map_ok) {
        // NEOTKO_PHOTOMODE_TAG s242 (F2.5): the spread widens with the tier so that quadrupling
        // the resolution buys less aliasing rather than a harder edge. 1.0 outside Photo Mode.
        const float texel = photo_shadow_pcf_spread() / (float)m_shadow_map_cache.res;
        lit_shader->set_uniform("u_light_proj_view", m_shadow_light_proj_view);
        lit_shader->set_uniform("u_shadow_texel", Vec2f(texel, texel));
        lit_shader->set_uniform("u_shadow_bias_min", st.override_libre ? st.shadow_bias_min : SHADOW_BIAS_MIN);
        lit_shader->set_uniform("u_shadow_bias_max", st.override_libre ? st.shadow_bias_max : SHADOW_BIAS_MAX);
        lit_shader->set_uniform("u_shadow_strength", st.override_libre ? st.shadow_strength : SHADOW_MAP_STRENGTH);
        lit_shader->set_uniform("u_shadow_normal_offset_mm", m_shadow_texel_world_mm * SHADOW_MAP_NORMAL_OFFSET_TEXELS);
    }
    else {
        // Keep the vertex stage's bias term at zero so v_shadow_coord stays well-defined even though
        // nothing will read it.
        lit_shader->set_uniform("u_shadow_normal_offset_mm", 0.0f);
    }
    glsafe(::glActiveTexture(GL_TEXTURE5));

    volumes.render(type, false, camera.get_view_matrix(), camera.get_projection_matrix(), {canvas_width, canvas_height}, filter, partly_inside_enable);
    lit_shader->set_uniform("emission_factor", 0.0f);
    lit_shader->stop_using();
    glsafe(::glActiveTexture(GL_TEXTURE6));
    glsafe(::glBindTexture(GL_TEXTURE_2D, 0));
    glsafe(::glActiveTexture(GL_TEXTURE5));
    glsafe(::glBindTexture(GL_TEXTURE_2D, 0));
    glsafe(::glActiveTexture(GL_TEXTURE0));

    // --- item 4.3: projected contact shadow — least-confidence sub-item of this whole plan.
    // Kept last/optional so it's trivial to skip per-caller without touching the AO path above.
    // IMPORTANT: this depth-TESTS against the bed (see render_volumes_shadow's own comment), so
    // it must be drawn AFTER the bed is in the depth/color buffer, not bundled unconditionally
    // into this same call — see render_volumes_shadow's caller-ordering note.
    if (with_shadow)
        render_volumes_shadow(volumes, type, canvas_width, canvas_height, camera, filter, partly_inside_enable);

    glsafe(::glDepthMask(GL_TRUE));
    return true;
}

// NEOTKO_LIBREMODE_TAG s228: standalone contact-shadow pass, split out of render_volumes_lit so
// callers whose bed is drawn AFTER their object pass (GLCanvas3D's Prepare tab: _render_objects
// runs before _render_bed) can invoke it separately, later in the frame, once the bed is actually
// in the depth/color buffer for this shadow to test against and blend onto — see the shadow's own
// depth-TESTED (not disabled) comment below. render_shells_lit's Preview caller doesn't need this
// split: GCodeViewer::render() already runs after _render_bed there, so it still gets the shadow
// bundled inline via render_volumes_lit(..., with_shadow=true, ...) above.
void GCodeViewer::render_volumes_shadow(GLVolumeCollection& volumes, GLVolumeCollection::ERenderType type,
                                         int canvas_width, int canvas_height, const Camera& camera,
                                         const std::function<bool(const GLVolume&)>& filter, bool partly_inside_enable)
{
    GLShaderProgram* shadow_shader = wxGetApp().get_shader("shells_shadow");
    if (shadow_shader == nullptr)
        return;

    // NEOTKO_SHADOW_TAG s229: this planar pass DELIBERATELY survives the Fase 2 shadow map. The map
    // only darkens fragments drawn by shells_lit, and the printbed is not one of `volumes` — it is
    // drawn separately with the "printbed" shader — so without this pass the bed would lose its
    // shadow entirely. The two do not double-darken: this quad sits at world z=0.001 and is
    // depth-tested, so it only survives where the bed itself is the nearest surface. Both now project
    // along the same world LIGHT_TOP_DIR, so for the first time the bed shadow and the object shadow
    // agree on where the light is. Making the bed a real shadow RECEIVER means touching printbed.fs —
    // logged as the §6 follow-up in docs/FUTURE/SHADOWS_REALISTIC_CAST_RESEARCH.md, not done here.
    //
    // NEOTKO_REALCOLOR_TAG s166 (item 4.3): flattens volumes onto the bed (world z=0)
    // along LIGHT_TOP_DIR and draws a translucent contact shadow, stencil-deduped so
    // overlapping silhouettes don't double-darken the same bed pixel. Depth-TESTED (not
    // disabled) so the shadow correctly hides behind any already depth-written geometry
    // (bed/printer model) at that pixel — see shells_shadow.vs for why it needs
    // volume_world_matrix/u_view_matrix kept apart instead of the pre-composed
    // view_model_matrix every other shells shader uses.
    glsafe(::glEnable(GL_STENCIL_TEST));
    glsafe(::glClear(GL_STENCIL_BUFFER_BIT));
    glsafe(::glStencilFunc(GL_NOTEQUAL, 1, 0xFF));
    glsafe(::glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE));
    glsafe(::glEnable(GL_DEPTH_TEST));
    glsafe(::glDepthFunc(GL_LESS));
    glsafe(::glDepthMask(GL_FALSE));
    // Force blending explicitly instead of relying on `type` == Transparent to trigger
    // render()'s internal auto-blend (3DScene.cpp) — for ERenderType::Opaque callers
    // (e.g. the Prepare tab) that auto-enable never fires, and this shadow quad must
    // always alpha-blend against the bed regardless of which volumes it's built from.
    glsafe(::glEnable(GL_BLEND));
    glsafe(::glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA));

    shadow_shader->start_using();
    shadow_shader->set_uniform("u_view_matrix", camera.get_view_matrix());
    shadow_shader->set_uniform("u_shadow_color", SHELLS_SHADOW_COLOR);
    // NEOTKO_PHOTOMODE_TAG s242: same world aim the shadow map uses, so the two stay in agreement
    // when the light moves — see the s229 note above about them finally agreeing at all.
    // Vec3f(...) around the cast, not a bare .cast<float>(): Eigen returns a lazy CwiseUnaryOp
    // expression, which is convertible to several of set_uniform's overloads at once and makes the
    // call ambiguous. Forcing the concrete type picks the Vec3f overload.
    shadow_shader->set_uniform("u_light_key_dir_world", Vec3f(photo_key_dir_world().cast<float>()));
    // Same set of volumes as the lit pass, so the shadow matches exactly what's actually visible.
    static const bool nk_no_shared = std::getenv("ORCA_NO_SHAREDVERTS") != nullptr; // NEOTKO_SHAREDVERTS_TAG 4-nov
    GLModel::s_prefer_shared = !nk_no_shared;
    volumes.render(type, false, camera.get_view_matrix(), camera.get_projection_matrix(), {canvas_width, canvas_height}, filter, partly_inside_enable);
    GLModel::s_prefer_shared = false; // NEOTKO_SHAREDVERTS_TAG 4-nov
    shadow_shader->stop_using();

    glsafe(::glDisable(GL_BLEND));
    glsafe(::glDisable(GL_STENCIL_TEST));
    glsafe(::glDepthMask(GL_TRUE));
}

//BBS
void GCodeViewer::render_all_plates_stats(const std::vector<const GCodeProcessorResult*>& gcode_result_list, bool show /*= true*/) const {
    if (!show || gcode_result_list.empty())
        return;
    for (const GCodeProcessorResult* gcode_result : gcode_result_list) {
        if (gcode_result == nullptr || gcode_result->moves.empty())
            return;
    }
    ImGuiWrapper& imgui = *wxGetApp().imgui();

    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f * m_scale); // ORCA add window rounding to modernize / match style
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0, 10.0 * m_scale));
    ImGui::PushStyleColor(ImGuiCol_Separator, ImVec4(1.0f, 1.0f, 1.0f, 0.6f));
    ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0.00f, 0.68f, 0.26f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImVec4(0.00f, 0.68f, 0.26f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, ImVec4(0.42f, 0.42f, 0.42f, 1.00f));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabHovered, ImVec4(0.93f, 0.93f, 0.93f, 1.00f));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabActive, ImVec4(0.93f, 0.93f, 0.93f, 1.00f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(340.f * m_scale * imgui.scaled(1.0f / 15.0f), 0));

    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), 0, ImVec2(0.5f, 0.5f));
    ImGui::Begin(_L("Statistics of All Plates").c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse);
    ImDrawList* draw_list = ImGui::GetWindowDrawList();

    std::vector<float> filament_diameters = gcode_result_list.front()->filament_diameters;
    std::vector<float> filament_densities = gcode_result_list.front()->filament_densities;
    std::vector<ColorRGBA> filament_colors;
    decode_colors(wxGetApp().plater()->get_extruder_colors_from_plater_config(gcode_result_list.back()), filament_colors);

    for (size_t i = 0; i < filament_colors.size(); i++) {
        filament_colors[i] = adjust_color_for_rendering(filament_colors[i]);
    }

    bool imperial_units = wxGetApp().app_config->get("use_inches") == "1";
    float window_padding = 4.0f * m_scale;
    const float icon_size = ImGui::GetTextLineHeight() * 0.7;
    std::map<std::string, float> offsets;
    std::map<int, double> model_volume_of_extruders_all_plates; // map<extruder_idx, volume>
    std::map<int, double> flushed_volume_of_extruders_all_plates; // map<extruder_idx, flushed volume>
    std::map<int, double> wipe_tower_volume_of_extruders_all_plates; // map<extruder_idx, flushed volume>
    std::map<int, double> support_volume_of_extruders_all_plates; // map<extruder_idx, flushed volume>
    std::set<int> all_extruder_ids;
    std::vector<double> model_used_filaments_m_all_plates;
    std::vector<double> model_used_filaments_g_all_plates;
    std::vector<double> flushed_filaments_m_all_plates;
    std::vector<double> flushed_filaments_g_all_plates;
    std::vector<double> wipe_tower_used_filaments_m_all_plates;
    std::vector<double> wipe_tower_used_filaments_g_all_plates;
    std::vector<double> support_used_filaments_m_all_plates;
    std::vector<double> support_used_filaments_g_all_plates;
    float total_time_all_plates = 0.0f;
    float total_cost_all_plates = 0.0f;
    bool show_detailed_statistics_page = false;
    struct ColumnData {
        enum {
            Model = 1,
            Flushed = 2,
            WipeTower = 4,
            Support = 1 << 3,
        };
    };
    int displayed_columns = 0;
    auto max_width = [](const std::vector<std::string>& items, const std::string& title, float extra_size = 0.0f) {
        float ret = ImGui::CalcTextSize(title.c_str()).x;
        for (const std::string& item : items) {
            ret = std::max(ret, extra_size + ImGui::CalcTextSize(item.c_str()).x);
        }
        return ret;
    };
    auto calculate_offsets = [max_width, window_padding](const std::vector<std::pair<std::string, std::vector<::string>>>& title_columns, float extra_size = 0.0f) {
        const ImGuiStyle& style = ImGui::GetStyle();
        std::vector<float> offsets;
        offsets.push_back(max_width(title_columns[0].second, title_columns[0].first, extra_size) + 3.0f * style.ItemSpacing.x + style.WindowPadding.x);
        for (size_t i = 1; i < title_columns.size() - 1; i++)
            offsets.push_back(offsets.back() + max_width(title_columns[i].second, title_columns[i].first) + style.ItemSpacing.x);
        if (title_columns.back().first == _u8L("Display"))
            offsets.back() = ImGui::GetWindowWidth() - ImGui::CalcTextSize(_u8L("Display").c_str()).x - ImGui::GetFrameHeight() / 2 - 2 * window_padding;

        float average_col_width = ImGui::GetWindowWidth() / static_cast<float>(title_columns.size());
        std::vector<float> ret;
        ret.push_back(0);
        for (size_t i = 1; i < title_columns.size(); i++) {
            ret.push_back(std::max(offsets[i - 1], i * average_col_width));
        }

        return ret;
    };
    auto append_item = [icon_size, &imgui, imperial_units, &window_padding, &draw_list, this](const ColorRGBA& color, const std::vector<std::pair<std::string, float>>& columns_offsets)
    {
        // render icon
        ImVec2 pos = ImVec2(ImGui::GetCursorScreenPos().x + window_padding * 3, ImGui::GetCursorScreenPos().y);

        draw_list->AddRectFilled({ pos.x + 1.0f * m_scale, pos.y + 3.0f * m_scale }, { pos.x + icon_size - 1.0f * m_scale, pos.y + icon_size + 1.0f * m_scale },
            ImGuiWrapper::to_ImU32(color));

        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(20.0 * m_scale, 6.0 * m_scale));

        // render selectable
        ImGui::Dummy({ 0.0, 0.0 });
        ImGui::SameLine();

        // render column item
        {
            float dummy_size = ImGui::GetStyle().ItemSpacing.x + icon_size;
            ImGui::SameLine(dummy_size);
            imgui.text(columns_offsets[0].first);

            for (auto i = 1; i < columns_offsets.size(); i++) {
                ImGui::SameLine(columns_offsets[i].second);
                imgui.text(columns_offsets[i].first);
            }
        }

        ImGui::PopStyleVar(1);
    };
    auto append_headers = [&imgui](const std::vector<std::pair<std::string, float>>& title_offsets) {
        for (size_t i = 0; i < title_offsets.size(); i++) {
            ImGui::SameLine(title_offsets[i].second);
            imgui.bold_text(title_offsets[i].first);
        }
        ImGui::Separator();
    };
    auto get_used_filament_from_volume = [this, imperial_units, &filament_diameters, &filament_densities](double volume, int extruder_id) {
        if (extruder_id < 0 || static_cast<size_t>(extruder_id) >= filament_diameters.size() ||
            static_cast<size_t>(extruder_id) >= filament_densities.size())
            return std::pair<double, double>{ 0.0, 0.0 };

        double koef = imperial_units ? 1.0 / GizmoObjectManipulation::in_to_mm : 0.001;
        std::pair<double, double> ret = { koef * volume / (PI * sqr(0.5 * filament_diameters[extruder_id])),
                                            volume * filament_densities[extruder_id] * 0.001 };
        return ret;
    };

    ImGui::Dummy({ window_padding, window_padding });
    ImGui::SameLine();
    // title and item data
    {
        PartPlateList& plate_list = wxGetApp().plater()->get_partplate_list();
        for (auto plate : plate_list.get_nonempty_plate_list())
        {
            if (plate == nullptr || plate->get_slice_result() == nullptr)
                continue;

            auto plate_print_statistics = plate->get_slice_result()->print_statistics;
            for (const auto& [extruder_id, model_volume] : plate_print_statistics.model_volumes_per_extruder) {
                model_volume_of_extruders_all_plates[extruder_id] += model_volume;
            }
            for (const auto& [extruder_id, flush_volume] : plate_print_statistics.flush_per_filament) {
                flushed_volume_of_extruders_all_plates[extruder_id] += flush_volume;
            }
            for (const auto& [extruder_id, wipe_tower_volume] : plate_print_statistics.wipe_tower_volumes_per_extruder) {
                wipe_tower_volume_of_extruders_all_plates[extruder_id] += wipe_tower_volume;
            }
            for (const auto& [extruder_id, support_volume] : plate_print_statistics.support_volumes_per_extruder) {
                support_volume_of_extruders_all_plates[extruder_id] += support_volume;
            }
            const PrintEstimatedStatistics::Mode& plate_time_mode = plate_print_statistics.modes[static_cast<size_t>(m_time_estimate_mode)];
            total_time_all_plates += plate_time_mode.time;
            
            Print     *print;
            plate->get_print((PrintBase **) &print, nullptr, nullptr);
            if (print != nullptr)
                total_cost_all_plates += print->print_statistics().total_cost;
        }
       
        for (auto it = model_volume_of_extruders_all_plates.begin(); it != model_volume_of_extruders_all_plates.end(); it++)
            all_extruder_ids.insert(it->first);
        for (auto it = flushed_volume_of_extruders_all_plates.begin(); it != flushed_volume_of_extruders_all_plates.end(); it++)
            all_extruder_ids.insert(it->first);
        for (auto it = wipe_tower_volume_of_extruders_all_plates.begin(); it != wipe_tower_volume_of_extruders_all_plates.end(); it++)
            all_extruder_ids.insert(it->first);
        for (auto it = support_volume_of_extruders_all_plates.begin(); it != support_volume_of_extruders_all_plates.end(); it++)
            all_extruder_ids.insert(it->first);

        for (auto it = all_extruder_ids.begin(); it != all_extruder_ids.end(); it++) {
            int extruder_id = *it;

            auto model_it = model_volume_of_extruders_all_plates.find(extruder_id);
            double model_vol = model_it != model_volume_of_extruders_all_plates.end() ? model_it->second : 0.0;
            auto [model_used_filament_m, model_used_filament_g] = get_used_filament_from_volume(model_vol, extruder_id);
            if (model_used_filament_m != 0.0 || model_used_filament_g != 0.0)
                displayed_columns |= ColumnData::Model;
            model_used_filaments_m_all_plates.push_back(model_used_filament_m);
            model_used_filaments_g_all_plates.push_back(model_used_filament_g);

            auto flush_it = flushed_volume_of_extruders_all_plates.find(extruder_id);
            double flush_vol = flush_it != flushed_volume_of_extruders_all_plates.end() ? flush_it->second : 0.0;
            auto [flushed_filament_m, flushed_filament_g] = get_used_filament_from_volume(flush_vol, extruder_id);
            if (flushed_filament_m != 0.0 || flushed_filament_g != 0.0)
                displayed_columns |= ColumnData::Flushed;
            flushed_filaments_m_all_plates.push_back(flushed_filament_m);
            flushed_filaments_g_all_plates.push_back(flushed_filament_g);

            auto wipe_it = wipe_tower_volume_of_extruders_all_plates.find(extruder_id);
            double wipe_vol = wipe_it != wipe_tower_volume_of_extruders_all_plates.end() ? wipe_it->second : 0.0;
            auto [wipe_tower_filament_m, wipe_tower_filament_g] = get_used_filament_from_volume(wipe_vol, extruder_id);
            if (wipe_tower_filament_m != 0.0 || wipe_tower_filament_g != 0.0)
                displayed_columns |= ColumnData::WipeTower;
            wipe_tower_used_filaments_m_all_plates.push_back(wipe_tower_filament_m);
            wipe_tower_used_filaments_g_all_plates.push_back(wipe_tower_filament_g);

            auto support_it = support_volume_of_extruders_all_plates.find(extruder_id);
            double support_vol = support_it != support_volume_of_extruders_all_plates.end() ? support_it->second : 0.0;
            auto [support_filament_m, support_filament_g] = get_used_filament_from_volume(support_vol, extruder_id);
            if (support_filament_m != 0.0 || support_filament_g != 0.0)
                displayed_columns |= ColumnData::Support;
            support_used_filaments_m_all_plates.push_back(support_filament_m);
            support_used_filaments_g_all_plates.push_back(support_filament_g);
        }

        char buff[64];
        double longest_str = 0.0;
        for (auto i : model_used_filaments_g_all_plates) {
            if (i > longest_str)
                longest_str = i;
        }
        ::sprintf(buff, "%.2f", longest_str);

        std::vector<std::pair<std::string, std::vector<::string>>> title_columns;
        if (displayed_columns & ColumnData::Model) {
            title_columns.push_back({ _u8L("Filament"), {""} });
            title_columns.push_back({ _u8L("Model"), {buff} });
        }
        if (displayed_columns & ColumnData::Support) {
            title_columns.push_back({ _u8L("Support"), {buff} });
        }
        if (displayed_columns & ColumnData::Flushed) {
            title_columns.push_back({ _u8L("Flushed"), {buff} });
        }
        if (displayed_columns & ColumnData::WipeTower) {
            title_columns.push_back({ _u8L("Tower"), {buff} });
        }
        if ((displayed_columns & ~ColumnData::Model) > 0) {
            title_columns.push_back({ _u8L("Total"), {buff} });
        }
        auto offsets_ = calculate_offsets(title_columns, icon_size);
        std::vector<std::pair<std::string, float>> title_offsets;
        for (int i = 0; i < offsets_.size(); i++) {
            title_offsets.push_back({ title_columns[i].first, offsets_[i] });
            offsets[title_columns[i].first] = offsets_[i];
        }
        append_headers(title_offsets);
    }

    // item
    {
        size_t i = 0;
        for (auto it = all_extruder_ids.begin(); it != all_extruder_ids.end(); it++) {
            int extruder_id = *it;
            if (i < model_used_filaments_m_all_plates.size() && i < model_used_filaments_g_all_plates.size()) {
                std::vector<std::pair<std::string, float>> columns_offsets;
                columns_offsets.push_back({ std::to_string(extruder_id + 1), offsets[_u8L("Filament")]});

                char buf[64];
                double unit_conver = imperial_units ? GizmoObjectManipulation::oz_to_g : 1.0;

                float column_sum_m = 0.0f;
                float column_sum_g = 0.0f;
                if (displayed_columns & ColumnData::Model) {
                    if ((displayed_columns & ~ColumnData::Model) > 0)
                        ::sprintf(buf, imperial_units ? "%.2f in\n%.2f oz" : "%.2f m\n%.2f g", model_used_filaments_m_all_plates[i], model_used_filaments_g_all_plates[i] / unit_conver);
                    else
                        ::sprintf(buf, imperial_units ? "%.2f in    %.2f oz" : "%.2f m    %.2f g", model_used_filaments_m_all_plates[i], model_used_filaments_g_all_plates[i] / unit_conver);
                    columns_offsets.push_back({ buf, offsets[_u8L("Model")] });
                    column_sum_m += model_used_filaments_m_all_plates[i];
                    column_sum_g += model_used_filaments_g_all_plates[i];
                }
                if (displayed_columns & ColumnData::Support) {
                    ::sprintf(buf, imperial_units ? "%.2f in\n%.2f oz" : "%.2f m\n%.2f g", support_used_filaments_m_all_plates[i], support_used_filaments_g_all_plates[i] / unit_conver);
                    columns_offsets.push_back({ buf, offsets[_u8L("Support")] });
                    column_sum_m += support_used_filaments_m_all_plates[i];
                    column_sum_g += support_used_filaments_g_all_plates[i];
                }
                if (displayed_columns & ColumnData::Flushed) {
                    ::sprintf(buf, imperial_units ? "%.2f in\n%.2f oz" : "%.2f m\n%.2f g", flushed_filaments_m_all_plates[i], flushed_filaments_g_all_plates[i] / unit_conver);
                    columns_offsets.push_back({ buf, offsets[_u8L("Flushed")] });
                    column_sum_m += flushed_filaments_m_all_plates[i];
                    column_sum_g += flushed_filaments_g_all_plates[i];
                }
                if (displayed_columns & ColumnData::WipeTower) {
                    ::sprintf(buf, imperial_units ? "%.2f in\n%.2f oz" : "%.2f m\n%.2f g", wipe_tower_used_filaments_m_all_plates[i], wipe_tower_used_filaments_g_all_plates[i] / unit_conver);
                    columns_offsets.push_back({ buf, offsets[_u8L("Tower")] });
                    column_sum_m += wipe_tower_used_filaments_m_all_plates[i];
                    column_sum_g += wipe_tower_used_filaments_g_all_plates[i];
                }
                if ((displayed_columns & ~ColumnData::Model) > 0) {
                    ::sprintf(buf, imperial_units ? "%.2f in\n%.2f oz" : "%.2f m\n%.2f g", column_sum_m, column_sum_g / unit_conver);
                    columns_offsets.push_back({ buf, offsets[_u8L("Total")] });
                }

                append_item(filament_colors[extruder_id], columns_offsets);
            }
            i++;
        }

        ImGui::Dummy(ImVec2(0.0f, ImGui::GetFontSize() * 0.1));
        ImGui::Dummy({ window_padding, window_padding });
        ImGui::SameLine();
        imgui.title(_u8L("Total Estimation"));

        ImGui::Dummy({ window_padding, window_padding });
        ImGui::SameLine();
        imgui.text(_u8L("Total time") + ":");
        ImGui::SameLine();
        imgui.text(short_time(get_time_dhms(total_time_all_plates)));

        ImGui::Dummy({ window_padding, window_padding });
        ImGui::SameLine();
        imgui.text(_u8L("Total cost") + ":");
        ImGui::SameLine();
        char buf[64];
        ::sprintf(buf, "%.2f", total_cost_all_plates);
        imgui.text(buf);
    }
    ImGui::End();
    ImGui::PopStyleColor(6);
    ImGui::PopStyleVar(3);
    return;
}

void GCodeViewer::render_legend(float &legend_height, int canvas_width, int canvas_height, int right_margin)
{
    if (!m_legend_enabled)
        return;

    const Size cnv_size = wxGetApp().plater()->get_current_canvas3D()->get_canvas_size();

    ImGuiWrapper& imgui = *wxGetApp().imgui();

    //BBS: GUI refactor: move to the right
    imgui.set_next_window_pos(float(canvas_width - right_margin * m_scale), 4.0f * m_scale, ImGuiCond_Always, 1.0f, 0.0f); // ORCA add a small gap to top to create seperation with main toolbar
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f * m_scale); // ORCA add window rounding to modernize / match style
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0,0.0));
    ImGui::PushStyleColor(ImGuiCol_Separator, ImVec4(1.0f,1.0f,1.0f,0.6f));
    ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0.00f, 0.59f, 0.53f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImVec4(0.00f, 0.59f, 0.53f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, ImVec4(0.42f, 0.42f, 0.42f, 1.00f));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabHovered, ImVec4(0.93f, 0.93f, 0.93f, 1.00f));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabActive, ImVec4(0.93f, 0.93f, 0.93f, 1.00f));
    ImGui::SetNextWindowBgAlpha(0.8f);
    const float max_height = 0.75f * static_cast<float>(cnv_size.get_height());
    const float child_height = 0.3333f * max_height;
    ImGui::SetNextWindowSizeConstraints({ 0.0f, 0.0f }, { -1.0f, max_height });
    imgui.begin(std::string("Legend"), ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoMove);

    enum class EItemType : unsigned char
    {
        Rect,
        Circle,
        Hexagon,
        Line,
        None
    };

    const PrintEstimatedStatistics::Mode& time_mode = m_print_statistics.modes[static_cast<size_t>(m_time_estimate_mode)];
    //BBS
    /*bool show_estimated_time = time_mode.time > 0.0f && (m_view_type == EViewType::FeatureType ||
        (m_view_type == EViewType::ColorPrint && !time_mode.custom_gcode_times.empty()));*/
    bool show_estimated = time_mode.time > 0.0f && (m_view_type == EViewType::FeatureType || m_view_type == EViewType::ColorPrint);

    const float icon_size = ImGui::GetTextLineHeight() * 0.7;
    //BBS GUI refactor
    //const float percent_bar_size = 2.0f * ImGui::GetTextLineHeight();
    const float percent_bar_size = 0;

    bool imperial_units = wxGetApp().app_config->get("use_inches") == "1";
    ImDrawList* draw_list = ImGui::GetWindowDrawList();
    ImVec2 pos_rect = ImGui::GetCursorScreenPos();
    float window_padding = 4.0f * m_scale;

    // ORCA dont use background on top bar to give modern look
    //draw_list->AddRectFilled(ImVec2(pos_rect.x,pos_rect.y - ImGui::GetStyle().WindowPadding.y),
    //ImVec2(pos_rect.x + ImGui::GetWindowWidth() + ImGui::GetFrameHeight(),pos_rect.y + ImGui::GetFrameHeight() + window_padding * 2.5),
    //ImGui::GetColorU32(ImVec4(0,0,0,0.3)));

    auto append_item = [icon_size, &imgui, imperial_units, &window_padding, &draw_list, this](
        EItemType type,
        const ColorRGBA& color,
        const std::vector<std::pair<std::string, float>>& columns_offsets,
        bool checkbox = true,
        float checkbox_pos = 0.f, // ORCA use calculated value for eye icon. Aligned to "Display" header or end of combo box 
        bool visible = true,
        std::function<void()> callback = nullptr)
    {
        // render icon
        ImVec2 pos = ImVec2(ImGui::GetCursorScreenPos().x + window_padding * 3, ImGui::GetCursorScreenPos().y);
        switch (type) {
        default:
        case EItemType::Rect: {
            draw_list->AddRectFilled({ pos.x + 1.0f * m_scale, pos.y + 3.0f * m_scale }, { pos.x + icon_size - 1.0f * m_scale, pos.y + icon_size + 1.0f * m_scale },
                                     ImGuiWrapper::to_ImU32(color));
            break;
        }
        case EItemType::Circle: {
            ImVec2 center(0.5f * (pos.x + pos.x + icon_size), 0.5f * (pos.y + pos.y + icon_size + 5.0f));
            draw_list->AddCircleFilled(center, 0.5f * icon_size, ImGuiWrapper::to_ImU32(color), 16);
            break;
        }
        case EItemType::Hexagon: {
            ImVec2 center(0.5f * (pos.x + pos.x + icon_size), 0.5f * (pos.y + pos.y + icon_size + 5.0f));
            draw_list->AddNgonFilled(center, 0.5f * icon_size, ImGuiWrapper::to_ImU32(color), 6);
            break;
        }
        case EItemType::Line: {
            draw_list->AddLine({ pos.x + 1, pos.y + icon_size + 2 }, { pos.x + icon_size - 1, pos.y + 4 }, ImGuiWrapper::to_ImU32(color), 3.0f);
            break;
        case EItemType::None:
            break;
        }
        }

        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(20.0 * m_scale, 6.0 * m_scale));

        // BBS render selectable
        ImGui::Dummy({ 0.0, 0.0 });
        ImGui::SameLine();
        if (callback) {
            ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f * m_scale);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0 * m_scale, 0.0));
            ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImVec4(1.00f, 0.68f, 0.26f, 0.0f));
            ImGui::PushStyleColor(ImGuiCol_HeaderActive, ImVec4(1.00f, 0.68f, 0.26f, 0.0f));
            ImGui::PushStyleColor(ImGuiCol_BorderActive, ImVec4(0.00f, 0.59f, 0.53f, 1.00f));
            float max_height = 0.f;
            for (auto column_offset : columns_offsets) {
                if (ImGui::CalcTextSize(column_offset.first.c_str()).y > max_height)
                    max_height = ImGui::CalcTextSize(column_offset.first.c_str()).y;
            }
            bool b_menu_item = ImGui::BBLMenuItem(("##" + columns_offsets[0].first).c_str(), nullptr, false, true, max_height);
            ImGui::PopStyleVar(2);
            ImGui::PopStyleColor(3);
            if (b_menu_item)
                callback();
            if (checkbox) {
                // ORCA replace checkboxes with eye icon
                // Use calculated position from argument. this method has predictable result compared to alingning button using window width
                // fixes slowly resizing window and endlessly expanding window when there is a miscalculation on position
                ImGui::SameLine(checkbox_pos);
                ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0, 0.0)); // ensure no padding active
                ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0, 0.0)); // ensure no item spacing active
                ImGui::Text("%s", into_u8(visible ? ImGui::VisibleIcon : ImGui::HiddenIcon).c_str());
                ImGui::PopStyleVar(2);
            }
        }

        // BBS render column item
        {
            if(callback && !checkbox && !visible)
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(172 / 255.0f, 172 / 255.0f, 172 / 255.0f, 1.00f));
            float dummy_size = type == EItemType::None ? window_padding * 3 : ImGui::GetStyle().ItemSpacing.x + icon_size;
            ImGui::SameLine(dummy_size);
            imgui.text(columns_offsets[0].first);

            for (auto i = 1; i < columns_offsets.size(); i++) {
                ImGui::SameLine(columns_offsets[i].second);
                imgui.text(columns_offsets[i].first);
            }
            if (callback && !checkbox && !visible)
                ImGui::PopStyleColor(1);
        }

        ImGui::PopStyleVar(1);

    };

    auto append_range = [append_item](const Extrusions::Range& range, unsigned int decimals) {
        auto append_range_item = [append_item](int i, float value, unsigned int decimals) {
            char buf[1024];
            ::sprintf(buf, "%.*f", decimals, value);
            append_item(EItemType::Rect, Range_Colors[i], { { buf , 0} });
        };

        if (range.count == 1)
            // single item use case
            append_range_item(0, range.min, decimals);
        else if (range.count == 2) {
            append_range_item(static_cast<int>(Range_Colors.size()) - 1, range.max, decimals);
            append_range_item(0, range.min, decimals);
        }
        else {
            const float step_size = range.step_size();
            for (int i = static_cast<int>(Range_Colors.size()) - 1; i >= 0; --i) {
                append_range_item(i, range.get_value_at_step(i), decimals);
            }
        }
    };

    auto append_headers = [&imgui, window_padding, this](const std::vector<std::pair<std::string, float>>& title_offsets) {
        for (size_t i = 0; i < title_offsets.size(); i++) {
            if (title_offsets[i].first == _u8L("Display")) { // ORCA Hide Display header
                ImGui::SameLine(title_offsets[i].second);
                ImGui::Dummy({16.f * m_scale, 1}); // 16(icon_size)
                continue;
            }
            ImGui::SameLine(title_offsets[i].second);
            imgui.bold_text(title_offsets[i].first);
        }
        // Ensure right padding
        ImGui::SameLine();
        ImGui::Dummy({window_padding, 1});
        ImGui::Separator();
    };

    auto max_width = [](const std::vector<std::string>& items, const std::string& title, float extra_size = 0.0f) {
        float ret = ImGui::CalcTextSize(title.c_str()).x;
        for (const std::string& item : items) {
            ret = std::max(ret, extra_size + ImGui::CalcTextSize(item.c_str()).x);
        }
        return ret;
    };

    auto calculate_offsets = [&imgui, max_width, window_padding, this](const std::vector<std::pair<std::string, std::vector<::string>>>& title_columns, float extra_size = 0.0f) {
            const ImGuiStyle& style = ImGui::GetStyle();
            std::vector<float> offsets;
            // ORCA increase spacing for more readable format. Using direct number requires much less code change in here. GetTextLineHeight for additional spacing for icon_size
            offsets.push_back(max_width(title_columns[0].second, title_columns[0].first, extra_size) + 12.f * m_scale + ImGui::GetTextLineHeight());
            for (size_t i = 1; i < title_columns.size() - 1; i++) // ORCA dont add extra spacing after icon / "Display" header
                offsets.push_back(offsets.back() + max_width(title_columns[i].second, title_columns[i].first) + ((title_columns[i].first == _u8L("Display") ? 0 : 12.f) * m_scale));
            if (title_columns.back().first == _u8L("Display") && title_columns.size() > 2)
                offsets[title_columns.size() - 2] -= 3.f; // ORCA reduce spacing after previous header

            float average_col_width = ImGui::GetWindowWidth() / static_cast<float>(title_columns.size());
            std::vector<float> ret;
            ret.push_back(0);
            for (size_t i = 1; i < title_columns.size(); i++) {
                ret.push_back(std::max(offsets[i - 1], i * average_col_width));
            }
            return ret;
    };

    auto color_print_ranges = [this](unsigned char extruder_id, const std::vector<CustomGCode::Item>& custom_gcode_per_print_z) {
        std::vector<std::pair<ColorRGBA, std::pair<double, double>>> ret;
        ret.reserve(custom_gcode_per_print_z.size());

        for (const auto& item : custom_gcode_per_print_z) {
            if (extruder_id + 1 != static_cast<unsigned char>(item.extruder))
                continue;

            if (item.type != ColorChange)
                continue;

            const std::vector<double> zs = m_layers.get_zs();
            auto lower_b = std::lower_bound(zs.begin(), zs.end(), item.print_z - epsilon());
            if (lower_b == zs.end())
                continue;

            const double current_z = *lower_b;
            const double previous_z = (lower_b == zs.begin()) ? 0.0 : *(--lower_b);

            // to avoid duplicate values, check adding values
            if (ret.empty() || !(ret.back().second.first == previous_z && ret.back().second.second == current_z))
            {
                ColorRGBA color;
                decode_color(item.color, color);
                ret.push_back({ color, { previous_z, current_z } });
            }
        }

        return ret;
    };

    auto upto_label = [](double z) {
        char buf[64];
        ::sprintf(buf, "%.2f", z);
        return _u8L("up to") + " " + std::string(buf) + " " + "mm";
    };

    auto above_label = [](double z) {
        char buf[64];
        ::sprintf(buf, "%.2f", z);
        return _u8L("above") + " " + std::string(buf) + " " + "mm";
    };

    auto fromto_label = [](double z1, double z2) {
        char buf1[64];
        ::sprintf(buf1, "%.2f", z1);
        char buf2[64];
        ::sprintf(buf2, "%.2f", z2);
        return _u8L("from") + " " + std::string(buf1) + " " + _u8L("to") + " " + std::string(buf2) + " " + "mm";
    };

    auto role_time_and_percent = [time_mode](ExtrusionRole role) {
        auto it = std::find_if(time_mode.roles_times.begin(), time_mode.roles_times.end(), [role](const std::pair<ExtrusionRole, float>& item) { return role == item.first; });
        return (it != time_mode.roles_times.end()) ? std::make_pair(it->second, it->second / time_mode.time) : std::make_pair(0.0f, 0.0f);
    };

    auto move_time_and_percent = [time_mode](EMoveType move_type) {
        auto it = std::find_if(time_mode.moves_times.begin(), time_mode.moves_times.end(), [move_type](const std::pair<EMoveType, float>& item) { return move_type == item.first; });
        return (it != time_mode.moves_times.end()) ? std::make_pair(it->second, it->second / time_mode.time) : std::make_pair(0.0f, 0.0f);
    };

    auto used_filament_per_role = [this, imperial_units](ExtrusionRole role) {
        auto it = m_print_statistics.used_filaments_per_role.find(role);
        if (it == m_print_statistics.used_filaments_per_role.end())
            return std::make_pair(0.0, 0.0);

        double koef        = imperial_units ? GizmoObjectManipulation::in_to_mm / 1000.0 : 1.0;
        double unit_conver = imperial_units ? GizmoObjectManipulation::oz_to_g : 1;
        return std::make_pair(it->second.first / koef, it->second.second / unit_conver);
    };

    // get used filament (meters and grams) from used volume in respect to the active extruder
    auto get_used_filament_from_volume = [this, imperial_units](double volume, int extruder_id) {
        double koef = imperial_units ? 1.0 / GizmoObjectManipulation::in_to_mm : 0.001;
        std::pair<double, double> ret = { koef * volume / (PI * sqr(0.5 * m_filament_diameters[extruder_id])),
                                          volume * m_filament_densities[extruder_id] * 0.001 };
        return ret;
    };

    //BBS display Color Scheme
    ImGui::Dummy({ window_padding, window_padding });
    ImGui::Dummy({ window_padding, window_padding });
    ImGui::SameLine(window_padding * 2); // ORCA Ignores item spacing to get perfect window margins since since this part uses dummies for window padding
    std::wstring btn_name;
    if (m_fold)
        btn_name = ImGui::UnfoldButtonIcon;
    else
        btn_name = ImGui::FoldButtonIcon;
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(84 / 255.f, 84 / 255.f, 90 / 255.f, 1.f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(84 / 255.f, 84 / 255.f, 90 / 255.f, 1.f));
    float calc_padding = (ImGui::GetFrameHeight() - 16 * m_scale) / 2;                      // ORCA calculated padding for 16x16 icon
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(calc_padding, calc_padding));    // ORCA Center icon with frame padding
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 3.0f * m_scale);                       // ORCA Match button style with combo box

    float button_width = 16 * m_scale + calc_padding * 2;                                   // ORCA match buttons height with combo box
    if (ImGui::Button(into_u8(btn_name).c_str(), ImVec2(button_width, button_width))) {
        m_fold = !m_fold;
    }

    ImGui::SameLine();
    const wchar_t gCodeToggle = ImGui::gCodeButtonIcon;
    if (ImGui::Button(into_u8(gCodeToggle).c_str(), ImVec2(button_width, button_width))) {
        wxGetApp().toggle_show_gcode_window();
        wxGetApp().plater()->get_current_canvas3D()->post_event(SimpleEvent(wxEVT_PAINT));
    }
    ImGui::PopStyleColor(3);
    ImGui::PopStyleVar(2);

    //imgui.bold_text(_u8L("Color Scheme"));
    push_combo_style();

    ImGui::SameLine();
    const char* view_type_value = view_type_items_str[m_view_type_sel].c_str();
    ImGuiComboFlags flags = ImGuiComboFlags_HeightLargest; // ORCA allow to fit all items to prevent scrolling on reaching last elements
    if (ImGui::BBLBeginCombo("", view_type_value, flags)) {
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 0.0f);
        for (int i = 0; i < view_type_items_str.size(); i++) {
            const bool is_selected = (m_view_type_sel == i);
            if (ImGui::BBLSelectable(view_type_items_str[i].c_str(), is_selected)) {
                m_fold = false;
                m_view_type_sel = i;
                set_view_type(view_type_items[m_view_type_sel]);
                reset_visible(view_type_items[m_view_type_sel]);
                // update buffers' render paths
                refresh_render_paths(false, false);
                update_moves_slider();
                wxGetApp().plater()->get_current_canvas3D()->set_as_dirty();
            }
            if (is_selected) {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::PopStyleVar(1);
        ImGui::EndCombo();
    }
    pop_combo_style();
    ImGui::SameLine(0, window_padding);               // ORCA Without (0,window_padding) it adds unnecessary item spacing after combo box
                                                      // ORCA predictable_icon_pos helpful when window size determined by combo box.
    float predictable_icon_pos = ImGui::GetCursorPosX() - icon_size - window_padding - ImGui::GetStyle().ItemSpacing.x - 1.f * m_scale; // 1 for border
    ImGui::Dummy({ window_padding, window_padding });
    ImGui::Dummy({ window_padding, window_padding }); // ORCA Matches top-bottom window paddings
    float window_width = ImGui::GetWindowWidth();     // ORCA Store window width

    if (m_fold) {
        legend_height = ImGui::GetFrameHeight() + window_padding * 4; // ORCA using 4 instead 2 gives correct toolbar margins while its folded
        ImGui::SameLine(window_width);                // ORCA use stored window width while folded. This prevents annoying position change on fold/expand button
        ImGui::Dummy({ 0, 0 });
        imgui.end();
        ImGui::PopStyleColor(6);
        ImGui::PopStyleVar(2);
        return;
    }

    // NEOTKO_GCODE_REPROCESSOR (s216): own tab in this combo instead of a floating window (user
    // request — "así no tenemos ventanas flotantes sueltas"), same integration pattern as
    // RealColor above. Short-circuits before the extrusion-role/time-estimate content below,
    // none of which applies to the rule editor. Mirrors the m_fold branch's cleanup exactly
    // (same window, same style pushes from the top of this function) since this reuses the
    // already-open "Legend" window rather than opening a second one.
    if (m_view_type == EViewType::GCodeReprocessor) {
        render_expert_gcode_reprocessor_panel();
        legend_height = ImGui::GetCurrentWindow()->Size.y;
        ImGui::Dummy({ window_padding, window_padding });
        imgui.end();
        ImGui::PopStyleColor(6);
        ImGui::PopStyleVar(2);
        return;
    }

    // data used to properly align items in columns when showing time
    std::vector<float> offsets;
    std::vector<std::string> labels;
    std::vector<std::string> times;
    std::string travel_time;
    std::vector<std::string> percents;
    std::vector<std::string> used_filaments_length;
    std::vector<std::string> used_filaments_weight;
    std::string travel_percent;
    std::vector<double> model_used_filaments_m;
    std::vector<double> model_used_filaments_g;
    double total_model_used_filament_m = 0, total_model_used_filament_g = 0;
    std::vector<double> flushed_filaments_m;
    std::vector<double> flushed_filaments_g;
    double total_flushed_filament_m = 0, total_flushed_filament_g = 0;
    std::vector<double> wipe_tower_used_filaments_m;
    std::vector<double> wipe_tower_used_filaments_g;
    double total_wipe_tower_used_filament_m = 0, total_wipe_tower_used_filament_g = 0;
    std::vector<double> support_used_filaments_m;
    std::vector<double> support_used_filaments_g;
    double total_support_used_filament_m = 0, total_support_used_filament_g = 0;
    struct ColumnData {
        enum {
            Model = 1,
            Flushed = 2,
            WipeTower = 4,
            Support = 1 << 3,
        };
    };
    int displayed_columns = 0;
    std::map<std::string, float> color_print_offsets;
    const PrintStatistics& ps = wxGetApp().plater()->get_partplate_list().get_current_fff_print().print_statistics();
    double koef = imperial_units ? GizmoObjectManipulation::in_to_mm : 1000.0;
    double unit_conver = imperial_units ? GizmoObjectManipulation::oz_to_g : 1;


    // used filament statistics
    for (size_t extruder_id : m_extruder_ids) {
        if (m_print_statistics.model_volumes_per_extruder.find(extruder_id) == m_print_statistics.model_volumes_per_extruder.end()) {
            model_used_filaments_m.push_back(0.0);
            model_used_filaments_g.push_back(0.0);
        }
        else {
            double volume = m_print_statistics.model_volumes_per_extruder.at(extruder_id);
            auto [model_used_filament_m, model_used_filament_g] = get_used_filament_from_volume(volume, extruder_id);
            model_used_filaments_m.push_back(model_used_filament_m);
            model_used_filaments_g.push_back(model_used_filament_g);
            total_model_used_filament_m += model_used_filament_m;
            total_model_used_filament_g += model_used_filament_g;
            displayed_columns |= ColumnData::Model;
        }
    }

    for (size_t extruder_id : m_extruder_ids) {
        if (m_print_statistics.wipe_tower_volumes_per_extruder.find(extruder_id) == m_print_statistics.wipe_tower_volumes_per_extruder.end()) {
            wipe_tower_used_filaments_m.push_back(0.0);
            wipe_tower_used_filaments_g.push_back(0.0);
        }
        else {
            double volume = m_print_statistics.wipe_tower_volumes_per_extruder.at(extruder_id);
            auto [wipe_tower_used_filament_m, wipe_tower_used_filament_g] = get_used_filament_from_volume(volume, extruder_id);
            wipe_tower_used_filaments_m.push_back(wipe_tower_used_filament_m);
            wipe_tower_used_filaments_g.push_back(wipe_tower_used_filament_g);
            total_wipe_tower_used_filament_m += wipe_tower_used_filament_m;
            total_wipe_tower_used_filament_g += wipe_tower_used_filament_g;
            displayed_columns |= ColumnData::WipeTower;
        }
    }

    for (size_t extruder_id : m_extruder_ids) {
        if (m_print_statistics.flush_per_filament.find(extruder_id) == m_print_statistics.flush_per_filament.end()) {
            flushed_filaments_m.push_back(0.0);
            flushed_filaments_g.push_back(0.0);
        }
        else {
            double volume = m_print_statistics.flush_per_filament.at(extruder_id);
            auto [flushed_filament_m, flushed_filament_g] = get_used_filament_from_volume(volume, extruder_id);
            flushed_filaments_m.push_back(flushed_filament_m);
            flushed_filaments_g.push_back(flushed_filament_g);
            total_flushed_filament_m += flushed_filament_m;
            total_flushed_filament_g += flushed_filament_g;
            displayed_columns |= ColumnData::Flushed;
        }
    }

    for (size_t extruder_id : m_extruder_ids) {
        if (m_print_statistics.support_volumes_per_extruder.find(extruder_id) == m_print_statistics.support_volumes_per_extruder.end()) {
            support_used_filaments_m.push_back(0.0);
            support_used_filaments_g.push_back(0.0);
        }
        else {
            double volume = m_print_statistics.support_volumes_per_extruder.at(extruder_id);
            auto [used_filament_m, used_filament_g] = get_used_filament_from_volume(volume, extruder_id);
            support_used_filaments_m.push_back(used_filament_m);
            support_used_filaments_g.push_back(used_filament_g);
            total_support_used_filament_m += used_filament_m;
            total_support_used_filament_g += used_filament_g;
            displayed_columns |= ColumnData::Support;
        }
    }


    // extrusion paths section -> title
    ImGui::Dummy({ window_padding, window_padding });
    ImGui::SameLine();
    switch (m_view_type)
    {
    case EViewType::FeatureType:
    {
        // calculate offsets to align time/percentage data
        char buffer[64];
        for (size_t i = 0; i < m_roles.size(); ++i) {
            ExtrusionRole role = m_roles[i];
            if (role < erCount) {
                labels.push_back(_u8L(ExtrusionEntity::role_to_string(role)));
                auto [time, percent] = role_time_and_percent(role);
                times.push_back((time > 0.0f) ? short_time(get_time_dhms(time)) : "");
                if (percent == 0) // ORCA remove % symbol from rows
                    ::sprintf(buffer, "0");
                else
                    percent > 0.001 ? ::sprintf(buffer, "%.1f", percent * 100) : ::sprintf(buffer, "<0.1");
                percents.push_back(buffer);

                auto [model_used_filament_m, model_used_filament_g] = used_filament_per_role(role);
                ::sprintf(buffer, imperial_units ? "%.2fin" : "%.2fm", model_used_filament_m); // ORCA dont use spacing between value and unit
                used_filaments_length.push_back(buffer);
                ::sprintf(buffer, imperial_units ? "%.2foz" : "%.2fg", model_used_filament_g); // ORCA dont use spacing between value and unit
                used_filaments_weight.push_back(buffer);
            }
        }

        //BBS: get travel time and percent
        {
            auto [time, percent] = move_time_and_percent(EMoveType::Travel);
            travel_time = (time > 0.0f) ? short_time(get_time_dhms(time)) : "";
            if (percent == 0) // ORCA remove % symbol from rows
                ::sprintf(buffer, "0");
            else
                percent > 0.001 ? ::sprintf(buffer, "%.1f", percent * 100) : ::sprintf(buffer, "<0.1");
            travel_percent = buffer;
        }

        // ORCA use % symbol for percentage and use "Usage" for "Used filaments"
        offsets = calculate_offsets({ {_u8L("Line Type"), labels}, {_u8L("Time"), times}, {"%", percents}, {"", used_filaments_length}, {"", used_filaments_weight}, {_u8L("Display"), {""}}}, icon_size);
        append_headers({{_u8L("Line Type"), offsets[0]}, {_u8L("Time"), offsets[1]}, {"%", offsets[2]}, {_u8L("Usage"), offsets[3]}, {_u8L("Display"), offsets[5]}});
        break;
    }
    case EViewType::Height:         { imgui.title(_u8L("Layer Height (mm)")); break; }
    case EViewType::Width:          { imgui.title(_u8L("Line Width (mm)")); break; }
    case EViewType::Feedrate:
    {
        imgui.title(_u8L("Speed (mm/s)"));
        break;
    }

    case EViewType::FanSpeed:       { imgui.title(_u8L("Fan Speed (%)")); break; }
    case EViewType::Temperature:    { imgui.title(_u8L("Temperature (°C)")); break; }
    case EViewType::VolumetricRate: { imgui.title(_u8L("Volumetric flow rate (mm³/s)")); break; }
    case EViewType::LayerTime:      { imgui.title(_u8L("Layer Time")); break; }
    case EViewType::LayerTimeLog:   { imgui.title(_u8L("Layer Time (log)")); break; }

    case EViewType::Tool:
    case EViewType::RealColor: // NEOTKO_REALCOLOR_TAG: M1, legend identical to Tool
    {
        // calculate used filaments data
        for (size_t extruder_id : m_extruder_ids) {
            if (m_print_statistics.model_volumes_per_extruder.find(extruder_id) == m_print_statistics.model_volumes_per_extruder.end())
                continue;
            double volume = m_print_statistics.model_volumes_per_extruder.at(extruder_id);

            auto [model_used_filament_m, model_used_filament_g] = get_used_filament_from_volume(volume, extruder_id);
            model_used_filaments_m.push_back(model_used_filament_m);
            model_used_filaments_g.push_back(model_used_filament_g);
        }

        // NEOTKO fix: calculate_offsets devuelve UNA entrada por columna. Con una sola columna,
        // offsets[1] (cabecera "Usage" y columna de gramos) leía memoria fuera del vector: en
        // unas máquinas salía basura ancha (se veía bien), en otras ~0 y el texto se montaba.
        {
            std::vector<std::string> usage_cells;
            char ubuf[64];
            for (size_t k = 0; k < model_used_filaments_m.size(); ++k) {
                ::sprintf(ubuf, imperial_units ? "%.2f in    %.2f g" : "%.2f m    %.2f g", model_used_filaments_m[k], model_used_filaments_g[k]);
                usage_cells.push_back(ubuf);
            }
            offsets = calculate_offsets({ { _u8L("Filament"), { "Extruder NNN" } }, { _u8L("Usage"), usage_cells } }, icon_size);
        }
        append_headers({ {_u8L("Filament"), offsets[0]}, {_u8L("Usage"), offsets[1]} });
        // NEOTKO_REALCOLOR_TAG: M6 — set expectations, this is an approximate optical
        // simulation (depth-peeled Beer-Lambert), not a guarantee of the final print color.
        if (m_view_type == EViewType::RealColor) {
            // NEOTKO 21-oct-2026: todo el bloque de RealColor va sangrado como las filas de filamentos
            // (la leyenda no tiene margen propio: WindowPadding 0) y con margen a la derecha, y cada
            // control con su etiqueta en una columna fija («Quality:», «Show:»), para que no quede
            // pegado al borde ni bailando (Sebas).
            const float rc_indent = window_padding * 3.0f;
            ImGui::Indent(rc_indent);
            imgui.text_colored(ImVec4(0.6f, 0.6f, 0.6f, 1.0f), _u8L("Approximated optical simulation —\nnot a guarantee of the final print color"));
            ImGui::Dummy({ 1.0f, 2.0f * m_scale });
            // NEOTKO_REALCOLOR_TAG s251b: puerta de entrada a la ventana de acabado por filamento.
            // Vive AQUÍ, en la leyenda de RealColor, por dos razones: sólo tiene sentido con esta
            // vista puesta (es lo único que lo consume), y esta leyenda ya es la lista de filamentos
            // de la escena — o sea que el usuario ya está mirando la tabla que la ventana edita.
            if (ImGui::Button(_u8L("Filament finish...").c_str()))
                m_realcolor_materials_panel_open = !m_realcolor_materials_panel_open;
            // NEOTKO_PHOTOMODE_TAG s253: puerta de entrada al MODO FOTO del visor de gcode.
            //
            // Va aquí, al lado del botón de acabado, por el mismo argumento que aquél: es la
            // esquina de la pantalla donde el usuario ya está mirando cuando piensa en cómo se ve
            // la pieza. Y a diferencia de Prepare, aquí NO hay columna de iconos de plato donde
            // colgarlo — la que hay pertenece a la escena 3D.
            //
            // El mismo botón entra y sale, y mientras el modo esté encendido esta leyenda sigue
            // dibujándose, así que **siempre hay una salida visible** además de Esc. Cuando llegue
            // la limpieza de escena y la leyenda se esconda, la salida tendrá que mudarse al panel
            // del modo (que ya tiene su botón "Exit photo mode") — anotado para no olvidarlo.
            if (photo_mode_available()) {
                ImGui::SameLine();
                const bool in_photo = photo_mode().active && photo_mode().owner == PhotoOwner::Preview;
                if (ImGui::Button((in_photo ? _u8L("Exit photo mode") : _u8L("Photo mode...")).c_str()))
                    wxGetApp().plater()->set_photo_mode(!in_photo, PhotoOwner::Preview);
            }
            ImGui::SameLine();
            ImGui::Dummy({ window_padding, 1.0f });   // margen derecho

            // Columna de etiquetas: lo que mida la más ancha, para que los controles empiecen alineados.
            const std::string lbl_quality = _u8L("Quality:");
            const std::string lbl_show    = _u8L("Show:");
            // (posición dentro de la ventana: ya incluye el sangrado)
            const float ctl_x = rc_indent
                + std::max(ImGui::CalcTextSize(lbl_quality.c_str()).x, ImGui::CalcTextSize(lbl_show.c_str()).x)
                + ImGui::GetStyle().ItemSpacing.x * 2.0f;
            auto label_cell = [&](const std::string& lbl) {
                ImGui::AlignTextToFramePadding();
                imgui.text(lbl);
                ImGui::SameLine(ctl_x);
            };

            // NEOTKO 20/21-oct-2026: Draft (ver m_realcolor_draft), POR DEFECTO desde el 21-oct: con el TD
            // en mm, la vista entera pela hasta ~75 capas y tarda 15–20 s por vista (log de Sebas); Draft,
            // 6 capas y sin supersample, ~1 s y casi el mismo color. Al cambiar se tira la caché para que
            // la vista se rehaga con la calidad nueva. La foto (Photo mode) va siempre entera.
            ImGui::Dummy({ 1.0f, 2.0f * m_scale });
            label_cell(lbl_quality);
            bool want_draft = m_realcolor_draft;
            if (ImGui::RadioButton(_u8L("Draft").c_str(), want_draft)) want_draft = true;
            if (ImGui::IsItemHovered())
                imgui.tooltip(_u8L("Fast: about a second per view.\n"
                                   "Looks only a few layers deep, so thick\n"
                                   "translucent areas can look a bit off.\n"
                                   "Good to find angles and check colours.").c_str(), ImGui::GetFontSize() * 20.0f);
            ImGui::SameLine();
            if (ImGui::RadioButton(_u8L("Full").c_str(), !want_draft)) want_draft = false;
            if (ImGui::IsItemHovered())
                imgui.tooltip(_u8L("Looks all the way through the plastic.\n"
                                   "Very demanding: can take 15-20 seconds\n"
                                   "every time the view changes.").c_str(), ImGui::GetFontSize() * 20.0f);
            ImGui::SameLine();
            ImGui::Dummy({ window_padding, 1.0f });   // margen derecho
            if (want_draft != m_realcolor_draft) {
                m_realcolor_draft = want_draft;
                m_realcolor_cache.valid = false;
            }
            // La línea de debajo dice qué estás viendo, sin tener que pasar el ratón por encima.
            ImGui::SetCursorPosX(ctl_x);
            imgui.text_colored(ImVec4(0.6f, 0.6f, 0.6f, 1.0f),
                               m_realcolor_draft ? _u8L("Fast preview, a few layers deep") : _u8L("Full depth, slow on every view"));

            // NEOTKO 21-oct-2026: quitar torre y soportes para ver solo la pieza impresa (como «ocultar
            // torre / soportes» de RealView). Son los mismos interruptores por tipo de línea que la leyenda
            // de Line Type, así que lo que se oculte aquí también se oculta allí, y al revés. La huella de
            // RealColor lleva esos interruptores (role_flags), así que se recalcula sola.
            // NEOTKO 21-oct-2026: van en su propia línea («Show:»), no detrás de Draft: en una sola fila la
            // leyenda se iba muy a la derecha (Sebas).
            auto rc_role_toggle = [this](const char* label, std::initializer_list<ExtrusionRole> roles, const std::string& tip) {
                bool shown = false;
                for (ExtrusionRole r : roles)
                    shown = shown || (m_extrusions.role_visibility_flags & (1 << r)) != 0;
                if (ImGui::Checkbox(label, &shown)) {
                    for (ExtrusionRole r : roles)
                        m_extrusions.role_visibility_flags = shown ? (m_extrusions.role_visibility_flags | (1 << r))
                                                                   : (m_extrusions.role_visibility_flags & ~(1 << r));
                    refresh_render_paths(false, false);
                    update_moves_slider();
                    wxGetApp().plater()->get_current_canvas3D()->set_as_dirty();
                }
                if (ImGui::IsItemHovered())
                    wxGetApp().imgui()->tooltip(tip.c_str(), ImGui::GetFontSize() * 20.0f);
            };
            label_cell(lbl_show);
            rc_role_toggle(_u8L("Wipe tower").c_str(), { erWipeTower }, _u8L("Show the wipe tower.\nUntick to see only the printed part."));
            ImGui::SameLine();
            rc_role_toggle(_u8L("Supports").c_str(), { erSupportMaterial, erSupportMaterialInterface, erSupportTransition },
                           _u8L("Show supports and support interfaces.\nUntick to see only the printed part."));
            ImGui::SameLine();
            ImGui::Dummy({ window_padding, 1.0f });   // margen derecho
            ImGui::Unindent(rc_indent);
        }
        break;
    }
    case EViewType::ColorPrint:
    {
        std::vector<std::string> total_filaments;
        char buffer[64];
        ::sprintf(buffer, imperial_units ? "%.2f in\n%.2f oz" : "%.2f m\n%.2f g", ps.total_used_filament / /*1000*/koef, ps.total_weight / unit_conver);
        total_filaments.push_back(buffer);


        std::vector<std::pair<std::string, std::vector<::string>>> title_columns;
        if (displayed_columns & ColumnData::Model) {
            title_columns.push_back({ _u8L("Filament"), {""} });
            title_columns.push_back({ _u8L("Model"), total_filaments });
        }
        if (displayed_columns & ColumnData::Support) {
            title_columns.push_back({ _u8L("Support"), total_filaments });
        }
        if (displayed_columns & ColumnData::Flushed) {
            title_columns.push_back({ _u8L("Flushed"), total_filaments });
        }
        if (displayed_columns & ColumnData::WipeTower) {
            title_columns.push_back({ _u8L("Tower"), total_filaments });
        }
        if ((displayed_columns & ~ColumnData::Model) > 0) {
            title_columns.push_back({ _u8L("Total"), total_filaments });
        }
        title_columns.push_back({ _u8L("Display"), {""}}); // ORCA Add spacing for eye icon. used as color_print_offsets[_u8L("Display")]
        auto offsets_ = calculate_offsets(title_columns, icon_size);
        std::vector<std::pair<std::string, float>> title_offsets;
        for (int i = 0; i < offsets_.size(); i++) {
            title_offsets.push_back({ title_columns[i].first, offsets_[i] });
            color_print_offsets[title_columns[i].first] = offsets_[i];
        }
        append_headers(title_offsets);

        break;
    }
    default: { break; }
    }

    auto append_option_item = [this, append_item](EMoveType type, std::vector<float> offsets) {
        auto append_option_item_with_type = [this, offsets, append_item](EMoveType type, const ColorRGBA& color, const std::string& label, bool visible) {
            append_item(EItemType::Rect, color, {{ label , offsets[0] }}, true, offsets.back()/*ORCA checkbox_pos*/, visible, [this, type, visible]() {
                m_buffers[buffer_id(type)].visible = !m_buffers[buffer_id(type)].visible;
                // update buffers' render paths
                refresh_render_paths(false, false);
                update_moves_slider();
                wxGetApp().plater()->get_current_canvas3D()->set_as_dirty();
                });
        };
        const bool visible = m_buffers[buffer_id(type)].visible;
        if (type == EMoveType::Travel) {
            //BBS: only display travel time in FeatureType view
            append_option_item_with_type(type, Travel_Colors[0], _u8L("Travel"), visible);
        }
        else if (type == EMoveType::Seam)
            append_option_item_with_type(type, Options_Colors[(int)EOptionsColors::Seams], _u8L("Seams"), visible);
        else if (type == EMoveType::Retract)
            append_option_item_with_type(type, Options_Colors[(int)EOptionsColors::Retractions], _u8L("Retract"), visible);
        else if (type == EMoveType::Unretract)
            append_option_item_with_type(type, Options_Colors[(int)EOptionsColors::Unretractions], _u8L("Unretract"), visible);
        else if (type == EMoveType::Tool_change)
            append_option_item_with_type(type, Options_Colors[(int)EOptionsColors::ToolChanges], _u8L("Filament Changes"), visible);
        else if (type == EMoveType::Wipe)
            append_option_item_with_type(type, Wipe_Color, _u8L("Wipe"), visible);
    };

    // extrusion paths section -> items
    switch (m_view_type)
    {
    case EViewType::FeatureType:
    {
        for (size_t i = 0; i < m_roles.size(); ++i) {
            ExtrusionRole role = m_roles[i];
            if (role >= erCount)
                continue;
            const bool visible = is_visible(role);
            std::vector<std::pair<std::string, float>> columns_offsets;
            columns_offsets.push_back({ labels[i], offsets[0] });
            columns_offsets.push_back({ times[i], offsets[1] });
            columns_offsets.push_back({percents[i], offsets[2]});
            columns_offsets.push_back({used_filaments_length[i], offsets[3]});
            columns_offsets.push_back({used_filaments_weight[i], offsets[4]});
            append_item(EItemType::Rect, Extrusion_Role_Colors[static_cast<unsigned int>(role)], columns_offsets,
                true, offsets.back(), visible, [this, role, visible]() {
                    m_extrusions.role_visibility_flags = visible ? m_extrusions.role_visibility_flags & ~(1 << role) : m_extrusions.role_visibility_flags | (1 << role);
                    // update buffers' render paths
                    refresh_render_paths(false, false);
                    update_moves_slider();
                    wxGetApp().plater()->get_current_canvas3D()->set_as_dirty();
                });
        }

        for(auto item : options_items) {
            if (item != EMoveType::Travel) {
                append_option_item(item, offsets);
            } else {
                //BBS: show travel time in FeatureType view
                const bool visible = m_buffers[buffer_id(item)].visible;
                std::vector<std::pair<std::string, float>> columns_offsets;
                columns_offsets.push_back({ _u8L("Travel"), offsets[0] });
                columns_offsets.push_back({ travel_time, offsets[1] });
                columns_offsets.push_back({ travel_percent, offsets[2] });
                append_item(EItemType::Rect, Travel_Colors[0], columns_offsets, true, offsets.back()/*ORCA checkbox_pos*/, visible, [this, item, visible]() {
                        m_buffers[buffer_id(item)].visible = !m_buffers[buffer_id(item)].visible;
                        // update buffers' render paths
                        refresh_render_paths(false, false);
                        update_moves_slider();
                        wxGetApp().plater()->get_current_canvas3D()->set_as_dirty();
                    });
            }
        }
        break;
    }
    case EViewType::Height:         { append_range(m_extrusions.ranges.height, 2); break; }
    case EViewType::Width:          { append_range(m_extrusions.ranges.width, 2); break; }
    case EViewType::Feedrate:       {
        append_range(m_extrusions.ranges.feedrate, 0);
        ImGui::Spacing();
        ImGui::Dummy({ window_padding, window_padding });
        ImGui::SameLine();
        offsets = calculate_offsets({ { _u8L("Options"), { _u8L("Travel")}}, { _u8L("Display"), {""}} }, icon_size);
        append_headers({ {_u8L("Options"), offsets[0] }, { _u8L("Display"), offsets[1]} });
        const bool travel_visible = m_buffers[buffer_id(EMoveType::Travel)].visible;
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 3.0f));
        append_item(EItemType::None, Travel_Colors[0], { {_u8L("travel"), offsets[0] }}, true, predictable_icon_pos/*ORCA checkbox_pos*/, travel_visible, [this, travel_visible]() {
            m_buffers[buffer_id(EMoveType::Travel)].visible = !m_buffers[buffer_id(EMoveType::Travel)].visible;
            // update buffers' render paths, and update m_tools.m_tool_colors and m_extrusions.ranges
            refresh(*m_gcode_result, wxGetApp().plater()->get_extruder_colors_from_plater_config(m_gcode_result));
            update_moves_slider();
            wxGetApp().plater()->get_current_canvas3D()->set_as_dirty();
            });
        ImGui::PopStyleVar(1);
        break;
    }
    case EViewType::FanSpeed:       { append_range(m_extrusions.ranges.fan_speed, 0); break; }
    case EViewType::Temperature:    { append_range(m_extrusions.ranges.temperature, 0); break; }
    case EViewType::LayerTime:      { append_range(m_extrusions.ranges.layer_duration, true); break; }
    case EViewType::LayerTimeLog:   { append_range(m_extrusions.ranges.layer_duration_log, true); break; }
    case EViewType::VolumetricRate: { append_range(m_extrusions.ranges.volumetric_rate, 2); break; }
    case EViewType::Tool:
    case EViewType::RealColor: // NEOTKO_REALCOLOR_TAG: M1, legend identical to Tool
    {
        // shows only extruders actually used
        char buf[64];
        size_t i = 0;
        for (unsigned char extruder_id : m_extruder_ids) {
            ::sprintf(buf, imperial_units ? "%.2f in    %.2f g" : "%.2f m    %.2f g", model_used_filaments_m[i], model_used_filaments_g[i]);
            append_item(EItemType::Rect, m_tools.m_tool_colors[extruder_id], { { _u8L("Extruder") + " " + std::to_string(extruder_id + 1), offsets[0]}, {buf, offsets[1]} });
            i++;
        }
        break;
    }
    case EViewType::ColorPrint:
    {
        //BBS: replace model custom gcode with current plate custom gcode
        const std::vector<CustomGCode::Item>& custom_gcode_per_print_z = wxGetApp().is_editor() ? wxGetApp().plater()->model().get_curr_plate_custom_gcodes().gcodes : m_custom_gcode_per_print_z;
        size_t total_items = 1;
        // BBS: no ColorChange type, use ToolChange
        //for (size_t extruder_id : m_extruder_ids) {
        //    total_items += color_print_ranges(extruder_id, custom_gcode_per_print_z).size();
        //}

        const bool need_scrollable = static_cast<float>(total_items) * (icon_size + ImGui::GetStyle().ItemSpacing.y) > child_height;

        // add scrollable region, if needed
        if (need_scrollable)
            ImGui::BeginChild("color_prints", { -1.0f, child_height }, false);

        // shows only extruders actually used
        size_t i = 0;
        for (auto extruder_idx : m_extruder_ids) {
            const bool filament_visible = m_tools.m_tool_visibles[extruder_idx];
            if (i < model_used_filaments_m.size() && i < model_used_filaments_g.size()) {
                std::vector<std::pair<std::string, float>> columns_offsets;
                columns_offsets.push_back({ std::to_string(extruder_idx + 1), color_print_offsets[_u8L("Filament")]});

                char buf[64];
                float column_sum_m = 0.0f;
                float column_sum_g = 0.0f;
                if (displayed_columns & ColumnData::Model) {
                    if ((displayed_columns & ~ColumnData::Model) > 0)
                        ::sprintf(buf, imperial_units ? "%.2f in\n%.2f oz" : "%.2f m\n%.2f g", model_used_filaments_m[i], model_used_filaments_g[i] / unit_conver);
                    else
                        ::sprintf(buf, imperial_units ? "%.2f in    %.2f oz" : "%.2f m    %.2f g", model_used_filaments_m[i], model_used_filaments_g[i] / unit_conver);
                    columns_offsets.push_back({ buf, color_print_offsets[_u8L("Model")] });
                    column_sum_m += model_used_filaments_m[i];
                    column_sum_g += model_used_filaments_g[i];
                }
                if (displayed_columns & ColumnData::Support) {
                    ::sprintf(buf, imperial_units ? "%.2f in\n%.2f oz" : "%.2f m\n%.2f g", support_used_filaments_m[i], support_used_filaments_g[i] / unit_conver);
                    columns_offsets.push_back({ buf, color_print_offsets[_u8L("Support")] });
                    column_sum_m += support_used_filaments_m[i];
                    column_sum_g += support_used_filaments_g[i];
                }
                if (displayed_columns & ColumnData::Flushed) {
                    ::sprintf(buf, imperial_units ? "%.2f in\n%.2f oz" : "%.2f m\n%.2f g", flushed_filaments_m[i], flushed_filaments_g[i] / unit_conver);
                    columns_offsets.push_back({ buf, color_print_offsets[_u8L("Flushed")]});
                    column_sum_m += flushed_filaments_m[i];
                    column_sum_g += flushed_filaments_g[i];
                }
                if (displayed_columns & ColumnData::WipeTower) {
                    ::sprintf(buf, imperial_units ? "%.2f in\n%.2f oz" : "%.2f m\n%.2f g", wipe_tower_used_filaments_m[i], wipe_tower_used_filaments_g[i] / unit_conver);
                    columns_offsets.push_back({ buf, color_print_offsets[_u8L("Tower")] });
                    column_sum_m += wipe_tower_used_filaments_m[i];
                    column_sum_g += wipe_tower_used_filaments_g[i];
                }
                if ((displayed_columns & ~ColumnData::Model) > 0) {
                    ::sprintf(buf, imperial_units ? "%.2f in\n%.2f oz" : "%.2f m\n%.2f g", column_sum_m, column_sum_g / unit_conver);
                    columns_offsets.push_back({ buf, color_print_offsets[_u8L("Total")] });
                }

                float checkbox_pos = std::max(predictable_icon_pos, color_print_offsets[_u8L("Display")]); // ORCA prefer predictable_icon_pos when header not reacing end
                append_item(EItemType::Rect, m_tools.m_tool_colors[extruder_idx], columns_offsets, true, checkbox_pos/*ORCA*/, filament_visible, [this, extruder_idx]() {
                        m_tools.m_tool_visibles[extruder_idx] = !m_tools.m_tool_visibles[extruder_idx];
                        // update buffers' render paths
                        refresh_render_paths(false, false);
                        update_moves_slider();
                        wxGetApp().plater()->get_current_canvas3D()->set_as_dirty();
                    });
            }
            i++;
        }
        
        if (need_scrollable)
            ImGui::EndChild();

        // Sum of all rows
        char buf[64];
        if (m_extruder_ids.size() > 1) {
            // Separator
            ImGuiWindow* window = ImGui::GetCurrentWindow();
            const ImRect separator(ImVec2(window->Pos.x + window_padding * 3, window->DC.CursorPos.y), ImVec2(window->Pos.x + window->Size.x - window_padding * 3, window->DC.CursorPos.y + 1.0f));
            ImGui::ItemSize(ImVec2(0.0f, 0.0f));
            const bool item_visible = ImGui::ItemAdd(separator, 0);
            window->DrawList->AddLine(separator.Min, ImVec2(separator.Max.x, separator.Min.y), ImGui::GetColorU32(ImGuiCol_Separator));

            std::vector<std::pair<std::string, float>> columns_offsets;
            columns_offsets.push_back({ _u8L("Total"), color_print_offsets[_u8L("Filament")]});
            if (displayed_columns & ColumnData::Model) {
                if ((displayed_columns & ~ColumnData::Model) > 0)
                    ::sprintf(buf, imperial_units ? "%.2f in\n%.2f oz" : "%.2f m\n%.2f g", total_model_used_filament_m, total_model_used_filament_g / unit_conver);
                else
                    ::sprintf(buf, imperial_units ? "%.2f in    %.2f oz" : "%.2f m    %.2f g", total_model_used_filament_m, total_model_used_filament_g / unit_conver);
                columns_offsets.push_back({ buf, color_print_offsets[_u8L("Model")] });
            }
            if (displayed_columns & ColumnData::Support) {
                ::sprintf(buf, imperial_units ? "%.2f in\n%.2f oz" : "%.2f m\n%.2f g", total_support_used_filament_m, total_support_used_filament_g / unit_conver);
                columns_offsets.push_back({ buf, color_print_offsets[_u8L("Support")] });
            }
            if (displayed_columns & ColumnData::Flushed) {
                ::sprintf(buf, imperial_units ? "%.2f in\n%.2f oz" : "%.2f m\n%.2f g", total_flushed_filament_m, total_flushed_filament_g / unit_conver);
                columns_offsets.push_back({ buf, color_print_offsets[_u8L("Flushed")] });
            }
            if (displayed_columns & ColumnData::WipeTower) {
                ::sprintf(buf, imperial_units ? "%.2f in\n%.2f oz" : "%.2f m\n%.2f g", total_wipe_tower_used_filament_m, total_wipe_tower_used_filament_g / unit_conver);
                columns_offsets.push_back({ buf, color_print_offsets[_u8L("Tower")] });
            }
            if ((displayed_columns & ~ColumnData::Model) > 0) {
                ::sprintf(buf, imperial_units ? "%.2f in\n%.2f oz" : "%.2f m\n%.2f g", total_model_used_filament_m + total_support_used_filament_m + total_flushed_filament_m + total_wipe_tower_used_filament_m, 
                    (total_model_used_filament_g + total_support_used_filament_g + total_flushed_filament_g + total_wipe_tower_used_filament_g) / unit_conver);
                columns_offsets.push_back({ buf, color_print_offsets[_u8L("Total")] });
            }
            append_item(EItemType::None, m_tools.m_tool_colors[0], columns_offsets);
        }

        //BBS display filament change times
        ImGui::Dummy({window_padding, window_padding});
        ImGui::SameLine();
        imgui.text(_u8L("Filament change times") + ":");
        ImGui::SameLine();
        ::sprintf(buf, "%d", m_print_statistics.total_filamentchanges);
        imgui.text(buf);

        //BBS display cost
        ImGui::Dummy({ window_padding, window_padding });
        ImGui::SameLine();
        imgui.text(_u8L("Cost")+":");
        ImGui::SameLine();
        ::sprintf(buf, "%.2f", ps.total_cost);
        imgui.text(buf);

        break;
    }
    default: { break; }
    }

    // partial estimated printing time section
    if (m_view_type == EViewType::ColorPrint) {
        using Times = std::pair<float, float>;
        using TimesList = std::vector<std::pair<CustomGCode::Type, Times>>;

        // helper structure containig the data needed to render the time items
        struct PartialTime
        {
            enum class EType : unsigned char
            {
                Print,
                ColorChange,
                Pause
            };
            EType type;
            int extruder_id;
            ColorRGBA color1;
            ColorRGBA color2;
            Times times;
            std::pair<double, double> used_filament {0.0f, 0.0f};
        };
        using PartialTimes = std::vector<PartialTime>;

        auto generate_partial_times = [this, get_used_filament_from_volume](const TimesList& times, const std::vector<double>& used_filaments) {
            PartialTimes items;

            //BBS: replace model custom gcode with current plate custom gcode
            std::vector<CustomGCode::Item> custom_gcode_per_print_z = wxGetApp().is_editor() ? wxGetApp().plater()->model().get_curr_plate_custom_gcodes().gcodes : m_custom_gcode_per_print_z;
            // Upstream Snapmaker #743 (1ea4b31407): un resultado degenerado (gcode cuyo productor no
            // se reconocio) puede dejar extruders_count == 0 y custom gcodes que apuntan a extrusores
            // por encima de los colores/volumenes disponibles. Aqui abajo todo indice va comprobado.
            const size_t last_color_count = std::max<size_t>(m_extruders_count, 1);
            std::vector<ColorRGBA> last_color(last_color_count, ColorRGBA::GRAY());
            for (size_t i = 0; i < last_color_count && i < m_tools.m_tool_colors.size(); ++i) {
                last_color[i] = m_tools.m_tool_colors[i];
            }
            auto color_at = [&last_color](int extruder_id) {
                return (extruder_id >= 1 && static_cast<size_t>(extruder_id) <= last_color.size()) ?
                    last_color[extruder_id - 1] : ColorRGBA::GRAY();
            };
            auto used_filament_at =
                [this, get_used_filament_from_volume, &used_filaments](size_t idx, int extruder_id) {
                if (extruder_id < 1 || idx >= used_filaments.size())
                    return std::make_pair(0.0, 0.0);
                const size_t filament_id = static_cast<size_t>(extruder_id - 1);
                if (filament_id >= m_filament_diameters.size() || filament_id >= m_filament_densities.size())
                    return std::make_pair(0.0, 0.0);
                return get_used_filament_from_volume(used_filaments[idx], extruder_id - 1);
            };
            int last_extruder_id = 1;
            int color_change_idx = 0;
            for (const auto& time_rec : times) {
                switch (time_rec.first)
                {
                case CustomGCode::PausePrint: {
                    auto it = std::find_if(custom_gcode_per_print_z.begin(), custom_gcode_per_print_z.end(), [time_rec](const CustomGCode::Item& item) { return item.type == time_rec.first; });
                    if (it != custom_gcode_per_print_z.end()) {
                        items.push_back({ PartialTime::EType::Print, it->extruder, color_at(it->extruder),
                            ColorRGBA::BLACK(), time_rec.second });
                        items.push_back({ PartialTime::EType::Pause, it->extruder, ColorRGBA::BLACK(), ColorRGBA::BLACK(), time_rec.second });
                        custom_gcode_per_print_z.erase(it);
                    }
                    break;
                }
                case CustomGCode::ColorChange: {
                    auto it = std::find_if(custom_gcode_per_print_z.begin(), custom_gcode_per_print_z.end(), [time_rec](const CustomGCode::Item& item) { return item.type == time_rec.first; });
                    if (it != custom_gcode_per_print_z.end()) {
                        items.push_back({ PartialTime::EType::Print, it->extruder, color_at(it->extruder),
                            ColorRGBA::BLACK(), time_rec.second, used_filament_at(color_change_idx++, it->extruder) });
                        ColorRGBA color;
                        decode_color(it->color, color);
                        items.push_back({ PartialTime::EType::ColorChange, it->extruder, color_at(it->extruder), color, time_rec.second });
                        if (it->extruder >= 1 && static_cast<size_t>(it->extruder) <= last_color.size())
                            last_color[it->extruder - 1] = color;
                        last_extruder_id = it->extruder;
                        custom_gcode_per_print_z.erase(it);
                    }
                    else
                        items.push_back({ PartialTime::EType::Print, last_extruder_id, color_at(last_extruder_id),
                            ColorRGBA::BLACK(), time_rec.second, used_filament_at(color_change_idx++, last_extruder_id) });

                    break;
                }
                default: { break; }
                }
            }

            return items;
        };

        auto append_color_change = [&imgui](const ColorRGBA& color1, const ColorRGBA& color2, const std::array<float, 4>& offsets, const Times& times) {
            imgui.text(_u8L("Color change"));
            ImGui::SameLine();

            float icon_size = ImGui::GetTextLineHeight();
            ImDrawList* draw_list = ImGui::GetWindowDrawList();
            ImVec2 pos = ImGui::GetCursorScreenPos();
            pos.x -= 0.5f * ImGui::GetStyle().ItemSpacing.x;

            draw_list->AddRectFilled({ pos.x + 1.0f, pos.y + 1.0f }, { pos.x + icon_size - 1.0f, pos.y + icon_size - 1.0f },
                ImGuiWrapper::to_ImU32(color1));
            pos.x += icon_size;
            draw_list->AddRectFilled({ pos.x + 1.0f, pos.y + 1.0f }, { pos.x + icon_size - 1.0f, pos.y + icon_size - 1.0f },
                ImGuiWrapper::to_ImU32(color2));

            ImGui::SameLine(offsets[0]);
            imgui.text(short_time(get_time_dhms(times.second - times.first)));
        };

        auto append_print = [&imgui, imperial_units](const ColorRGBA& color, const std::array<float, 4>& offsets, const Times& times, std::pair<double, double> used_filament) {
            imgui.text(_u8L("Print"));
            ImGui::SameLine();

            float icon_size = ImGui::GetTextLineHeight();
            ImDrawList* draw_list = ImGui::GetWindowDrawList();
            ImVec2 pos = ImGui::GetCursorScreenPos();
            pos.x -= 0.5f * ImGui::GetStyle().ItemSpacing.x;

            draw_list->AddRectFilled({ pos.x + 1.0f, pos.y + 1.0f }, { pos.x + icon_size - 1.0f, pos.y + icon_size - 1.0f },
                ImGuiWrapper::to_ImU32(color));

            ImGui::SameLine(offsets[0]);
            imgui.text(short_time(get_time_dhms(times.second)));
            ImGui::SameLine(offsets[1]);
            imgui.text(short_time(get_time_dhms(times.first)));
            if (used_filament.first > 0.0f) {
                char buffer[64];
                ImGui::SameLine(offsets[2]);
                ::sprintf(buffer, imperial_units ? "%.2f in" : "%.2f m", used_filament.first);
                imgui.text(buffer);

                ImGui::SameLine(offsets[3]);
                ::sprintf(buffer, "%.2f g", used_filament.second);
                imgui.text(buffer);
            }
        };

        PartialTimes partial_times = generate_partial_times(time_mode.custom_gcode_times, m_print_statistics.volumes_per_color_change);
        if (!partial_times.empty()) {
            labels.clear();
            times.clear();

            for (const PartialTime& item : partial_times) {
                switch (item.type)
                {
                case PartialTime::EType::Print:       { labels.push_back(_u8L("Print")); break; }
                case PartialTime::EType::Pause:       { labels.push_back(_u8L("Pause")); break; }
                case PartialTime::EType::ColorChange: { labels.push_back(_u8L("Color change")); break; }
                }
                times.push_back(short_time(get_time_dhms(item.times.second)));
            }

            std::string longest_used_filament_string;
            for (const PartialTime& item : partial_times) {
                if (item.used_filament.first > 0.0f) {
                    char buffer[64];
                    ::sprintf(buffer, imperial_units ? "%.2f in" : "%.2f m", item.used_filament.first);
                    if (::strlen(buffer) > longest_used_filament_string.length())
                        longest_used_filament_string = buffer;
                }
            }

            //offsets = calculate_offsets(labels, times, { _u8L("Event"), _u8L("Remaining time"), _u8L("Duration"), longest_used_filament_string }, 2.0f * icon_size);

            //ImGui::Spacing();
            //append_headers({ _u8L("Event"), _u8L("Remaining time"), _u8L("Duration"), _u8L("Used filament") }, offsets);
            //const bool need_scrollable = static_cast<float>(partial_times.size()) * (icon_size + ImGui::GetStyle().ItemSpacing.y) > child_height;
            //if (need_scrollable)
            //    // add scrollable region
            //    ImGui::BeginChild("events", { -1.0f, child_height }, false);

            //for (const PartialTime& item : partial_times) {
            //    switch (item.type)
            //    {
            //    case PartialTime::EType::Print: {
            //        append_print(item.color1, offsets, item.times, item.used_filament);
            //        break;
            //    }
            //    case PartialTime::EType::Pause: {
            //        imgui.text(_u8L("Pause"));
            //        ImGui::SameLine(offsets[0]);
            //        imgui.text(short_time(get_time_dhms(item.times.second - item.times.first)));
            //        break;
            //    }
            //    case PartialTime::EType::ColorChange: {
            //        append_color_change(item.color1, item.color2, offsets, item.times);
            //        break;
            //    }
            //    }
            //}

            //if (need_scrollable)
            //    ImGui::EndChild();
        }
    }

    // travel paths section
    if (m_buffers[buffer_id(EMoveType::Travel)].visible) {
        switch (m_view_type)
        {
        case EViewType::Feedrate:
        case EViewType::Tool:
        case EViewType::ColorPrint: {
            break;
        }
        default: {
            // BBS GUI:refactor
            // title
            //ImGui::Spacing();
            //imgui.title(_u8L("Travel"));
            //// items
            //append_item(EItemType::Line, Travel_Colors[0], _u8L("Movement"));
            //append_item(EItemType::Line, Travel_Colors[1], _u8L("Extrusion"));
            //append_item(EItemType::Line, Travel_Colors[2], _u8L("Retraction"));

            break;
        }
        }
    }

    // wipe paths section
    //if (m_buffers[buffer_id(EMoveType::Wipe)].visible) {
    //    switch (m_view_type)
    //    {
    //    case EViewType::Feedrate:
    //    case EViewType::Tool:
    //    case EViewType::ColorPrint: { break; }
    //    default: {
    //        // title
    //        ImGui::Spacing();
    //        ImGui::Dummy({ window_padding, window_padding });
    //        ImGui::SameLine();
    //        imgui.title(_u8L("Wipe"));

    //        // items
    //        append_item(EItemType::Line, Wipe_Color, { {_u8L("Wipe"), 0} });

    //        break;
    //    }
    //    }
    //}

    auto any_option_available = [this]() {
        auto available = [this](EMoveType type) {
            const TBuffer& buffer = m_buffers[buffer_id(type)];
            return buffer.visible && buffer.has_data();
        };

        return available(EMoveType::Color_change) ||
            available(EMoveType::Custom_GCode) ||
            available(EMoveType::Pause_Print) ||
            available(EMoveType::Retract) ||
            available(EMoveType::Tool_change) ||
            available(EMoveType::Unretract) ||
            available(EMoveType::Seam);
    };

    //auto add_option = [this, append_item](EMoveType move_type, EOptionsColors color, const std::string& text) {
    //    const TBuffer& buffer = m_buffers[buffer_id(move_type)];
    //    if (buffer.visible && buffer.has_data())
    //        append_item(EItemType::Circle, Options_Colors[static_cast<unsigned int>(color)], text);
    //};

    /* BBS GUI refactor */
    // options section
    //if (any_option_available()) {
    //    // title
    //    ImGui::Spacing();
    //    imgui.title(_u8L("Options"));

    //    // items
    //    add_option(EMoveType::Retract, EOptionsColors::Retractions, _u8L("Retractions"));
    //    add_option(EMoveType::Unretract, EOptionsColors::Unretractions, _u8L("Deretractions"));
    //    add_option(EMoveType::Seam, EOptionsColors::Seams, _u8L("Seams"));
    //    add_option(EMoveType::Tool_change, EOptionsColors::ToolChanges, _u8L("Tool changes"));
    //    add_option(EMoveType::Color_change, EOptionsColors::ColorChanges, _u8L("Color changes"));
    //    add_option(EMoveType::Pause_Print, EOptionsColors::PausePrints, _u8L("Print pauses"));
    //    add_option(EMoveType::Custom_GCode, EOptionsColors::CustomGCodes, _u8L("Custom G-codes"));
    //}


    // settings section
    bool has_settings = false;
    has_settings |= !m_settings_ids.print.empty();
    has_settings |= !m_settings_ids.printer.empty();
    bool has_filament_settings = true;
    has_filament_settings &= !m_settings_ids.filament.empty();
    for (const std::string& fs : m_settings_ids.filament) {
        has_filament_settings &= !fs.empty();
    }
    has_settings |= has_filament_settings;
    //BBS: add only gcode mode
    bool show_settings = m_only_gcode_in_preview; //wxGetApp().is_gcode_viewer();
    show_settings &= (m_view_type == EViewType::FeatureType || m_view_type == EViewType::Tool);
    show_settings &= has_settings;
    if (show_settings) {
        auto calc_offset = [this]() {
            float ret = 0.0f;
            if (!m_settings_ids.printer.empty())
                ret = std::max(ret, ImGui::CalcTextSize((_u8L("Printer") + std::string(":")).c_str()).x);
            if (!m_settings_ids.print.empty())
                ret = std::max(ret, ImGui::CalcTextSize((_u8L("Print settings") + std::string(":")).c_str()).x);
            if (!m_settings_ids.filament.empty()) {
                for (unsigned char i : m_extruder_ids) {
                    ret = std::max(ret, ImGui::CalcTextSize((_u8L("Filament") + " " + std::to_string(i + 1) + ":").c_str()).x);
                }
            }
            if (ret > 0.0f)
                ret += 2.0f * ImGui::GetStyle().ItemSpacing.x;
            return ret;
        };

        ImGui::Spacing();
        imgui.title(_u8L("Settings"));

        float offset = calc_offset();

        if (!m_settings_ids.printer.empty()) {
            imgui.text(_u8L("Printer") + ":");
            ImGui::SameLine(offset);
            imgui.text(m_settings_ids.printer);
        }
        if (!m_settings_ids.print.empty()) {
            imgui.text(_u8L("Print settings") + ":");
            ImGui::SameLine(offset);
            imgui.text(m_settings_ids.print);
        }
        if (!m_settings_ids.filament.empty()) {
            for (unsigned char i : m_extruder_ids) {
                if (i < static_cast<unsigned char>(m_settings_ids.filament.size()) && !m_settings_ids.filament[i].empty()) {
                    std::string txt = _u8L("Filament");
                    txt += (m_extruder_ids.size() == 1) ? ":" : " " + std::to_string(i + 1);
                    imgui.text(txt);
                    ImGui::SameLine(offset);
                    imgui.text(m_settings_ids.filament[i]);
                }
            }
        }
    }
    // Custom G-code overview
    std::vector<CustomGCode::Item> custom_gcode_per_print_z = wxGetApp().is_editor() ?
                                                                  wxGetApp().plater()->model().get_curr_plate_custom_gcodes().gcodes :
                                                                  m_custom_gcode_per_print_z;
    if (custom_gcode_per_print_z.size() != 0) {
        float max_len = window_padding + 2 * ImGui::GetStyle().ItemSpacing.x;
        ImGui::Spacing();
        // Title Line
        std::string cgcode_title_str       = _u8L("Custom G-code");
        std::string cgcode_layer_str       = _u8L("Layer");
        std::string cgcode_time_str        =  _u8L("Time");
        // Types of custom gcode
        std::string cgcode_pause_str = _u8L("Pause");
        std::string cgcode_template_str= _u8L("Template");
        std::string cgcode_toolchange_str = _u8L("Tool Change");
        std::string cgcode_custom_str = _u8L("Custom");
        std::string cgcode_unknown_str = _u8L("Unknown");

        // Get longest String
        max_len += std::max(ImGui::CalcTextSize(cgcode_title_str.c_str()).x,
                                              std::max(ImGui::CalcTextSize(cgcode_pause_str.c_str()).x,
                                                       std::max(ImGui::CalcTextSize(cgcode_template_str.c_str()).x,
                                                                std::max(ImGui::CalcTextSize(cgcode_toolchange_str.c_str()).x,
                                                                         std::max(ImGui::CalcTextSize(cgcode_custom_str.c_str()).x,
                                                                                  ImGui::CalcTextSize(cgcode_unknown_str.c_str()).x))))

        );
       
        ImGui::Dummy(ImVec2(0.0f, ImGui::GetFontSize() * 0.1));
        ImGui::Dummy({window_padding, window_padding});
        ImGui::SameLine();
        imgui.title(cgcode_title_str,true);
        ImGui::SameLine(max_len);
        imgui.title(cgcode_layer_str, true);
        ImGui::SameLine(max_len*1.5);
        imgui.title(cgcode_time_str, false);

        for (Slic3r::CustomGCode::Item custom_gcode : custom_gcode_per_print_z) {
            ImGui::Dummy({window_padding, window_padding});
            ImGui::SameLine();

            switch (custom_gcode.type) {
            case PausePrint: imgui.text(cgcode_pause_str); break;
            case Template: imgui.text(cgcode_template_str); break;
            case ToolChange: imgui.text(cgcode_toolchange_str); break;
            case Custom: imgui.text(cgcode_custom_str); break;
            default: imgui.text(cgcode_unknown_str); break;
            }
            ImGui::SameLine(max_len);
            char buf[64];
            int  layer = m_layers.get_l_at(custom_gcode.print_z);
            ::sprintf(buf, "%d",layer );
            imgui.text(buf);
            ImGui::SameLine(max_len * 1.5);
            
            std::vector<float> layer_times = m_print_statistics.modes[static_cast<size_t>(PrintEstimatedStatistics::ETimeMode::Normal)].layers_times;
            float custom_gcode_time = 0;
            if (layer > 0)
            {
                for (int i = 0; i < layer-1; i++) {
                    custom_gcode_time += layer_times[i];
                }
            }
            imgui.text(short_time(get_time_dhms(custom_gcode_time)));

        }
    }


    // total estimated printing time section
    ImGui::Spacing();
    std::string time_title = m_view_type == EViewType::FeatureType ? _u8L("Total Estimation") : _u8L("Time Estimation");
    auto can_show_mode_button = [this](PrintEstimatedStatistics::ETimeMode mode) {
        bool show = false;
        if (m_print_statistics.modes.size() > 1 && m_print_statistics.modes[static_cast<size_t>(mode)].roles_times.size() > 0) {
            for (size_t i = 0; i < m_print_statistics.modes.size(); ++i) {
                if (i != static_cast<size_t>(mode) &&
                    m_print_statistics.modes[i].time > 0.0f &&
                    short_time(get_time_dhms(m_print_statistics.modes[static_cast<size_t>(mode)].time)) != short_time(get_time_dhms(m_print_statistics.modes[i].time))) {
                    show = true;
                    break;
                }
            }
        }
        return show;
    };
 if (can_show_mode_button(m_time_estimate_mode)) {
        switch (m_time_estimate_mode)
        {
        case PrintEstimatedStatistics::ETimeMode::Normal: { time_title += " [" + _u8L("Normal mode") + "]"; break; }
        default: { assert(false); break; }
        }
    }
    ImGui::Dummy(ImVec2(0.0f, ImGui::GetFontSize() * 0.1));
    ImGui::Dummy({ window_padding, window_padding });
    ImGui::SameLine();
    imgui.title(time_title);
    std::string total_filament_str = _u8L("Total Filament");
    std::string model_filament_str = _u8L("Model Filament");
    std::string cost_str = _u8L("Cost");
    std::string prepare_str = _u8L("Prepare time");
    std::string print_str = _u8L("Model printing time");
    std::string total_str = _u8L("Total time");
 float max_len = window_padding + 2 * ImGui::GetStyle().ItemSpacing.x;
    if (time_mode.layers_times.empty())
        max_len += ImGui::CalcTextSize(total_str.c_str()).x;
    else {
        if (m_view_type == EViewType::FeatureType)
            max_len += std::max(ImGui::CalcTextSize(cost_str.c_str()).x,
                std::max(ImGui::CalcTextSize(print_str.c_str()).x,
                    std::max(std::max(ImGui::CalcTextSize(prepare_str.c_str()).x, ImGui::CalcTextSize(total_str.c_str()).x),
                        std::max(ImGui::CalcTextSize(total_filament_str.c_str()).x, ImGui::CalcTextSize(model_filament_str.c_str()).x))));
        else
            max_len += std::max(ImGui::CalcTextSize(print_str.c_str()).x,
                (std::max(ImGui::CalcTextSize(prepare_str.c_str()).x, ImGui::CalcTextSize(total_str.c_str()).x)));
    }
    if (m_view_type == EViewType::FeatureType) {
        //BBS display filament cost
        ImGui::Dummy({ window_padding, window_padding });
        ImGui::SameLine();
        imgui.text(total_filament_str + ":");
        ImGui::SameLine(max_len);
        //BBS: use current plater's print statistics
        bool imperial_units = wxGetApp().app_config->get("use_inches") == "1";
        char buf[64];
        ::sprintf(buf, imperial_units ? "%.2f in" : "%.2f m", ps.total_used_filament / koef);
        imgui.text(buf);
        ImGui::SameLine();
        ::sprintf(buf, imperial_units ? "  %.2f oz" : "  %.2f g", ps.total_weight / unit_conver);
        imgui.text(buf);
        ImGui::Dummy({ window_padding, window_padding });
        ImGui::SameLine();
        imgui.text(model_filament_str + ":");
        ImGui::SameLine(max_len);
        auto exlude_m = total_support_used_filament_m + total_flushed_filament_m + total_wipe_tower_used_filament_m;
        auto exlude_g = total_support_used_filament_g + total_flushed_filament_g + total_wipe_tower_used_filament_g;
        ::sprintf(buf, imperial_units ? "%.2f in" : "%.2f m", ps.total_used_filament / koef - exlude_m);
        imgui.text(buf);
        ImGui::SameLine();
        ::sprintf(buf, imperial_units ? "  %.2f oz" : "  %.2f g", (ps.total_weight - exlude_g) / unit_conver);
        imgui.text(buf);
        //BBS: display cost of filaments
        ImGui::Dummy({ window_padding, window_padding });
        ImGui::SameLine();
        imgui.text(cost_str + ":");
        ImGui::SameLine(max_len);
        ::sprintf(buf, "%.2f", ps.total_cost);
        imgui.text(buf);
    }
     auto role_time = [time_mode](ExtrusionRole role) {
        auto it = std::find_if(time_mode.roles_times.begin(), time_mode.roles_times.end(), [role](const std::pair<ExtrusionRole, float>& item) { return role == item.first; });
            return (it != time_mode.roles_times.end()) ? it->second : 0.0f;
        };
    //BBS: start gcode is mostly same with prepeare time
    if (time_mode.prepare_time != 0.0f) {
        ImGui::Dummy({ window_padding, window_padding });
        ImGui::SameLine();
        imgui.text(prepare_str + ":");
        ImGui::SameLine(max_len);
        imgui.text(short_time(get_time_dhms(time_mode.prepare_time)));
    }
    ImGui::Dummy({ window_padding, window_padding });
    ImGui::SameLine();
    imgui.text(print_str + ":");
    ImGui::SameLine(max_len);
    imgui.text(short_time(get_time_dhms(time_mode.time - time_mode.prepare_time)));
    ImGui::Dummy({ window_padding, window_padding });
    ImGui::SameLine();
    imgui.text(total_str + ":");
    ImGui::SameLine(max_len);
    imgui.text(short_time(get_time_dhms(time_mode.time)));

    auto show_mode_button = [this, &imgui, can_show_mode_button](const wxString& label, PrintEstimatedStatistics::ETimeMode mode) {
        if (can_show_mode_button(mode)) {
            if (imgui.button(label)) {
                m_time_estimate_mode = mode;
#if ENABLE_ENHANCED_IMGUI_SLIDER_FLOAT
                imgui.set_requires_extra_frame();
#else
                wxGetApp().plater()->get_current_canvas3D()->set_as_dirty();
            wxGetApp().plater()->get_current_canvas3D()->request_extra_frame();
#endif // ENABLE_ENHANCED_IMGUI_SLIDER_FLOAT
            }
        }
    };

    switch (m_time_estimate_mode) {
    case PrintEstimatedStatistics::ETimeMode::Normal: {
        show_mode_button(_L("Switch to silent mode"), PrintEstimatedStatistics::ETimeMode::Stealth);
        break;
    }
    case PrintEstimatedStatistics::ETimeMode::Stealth: {
        show_mode_button(_L("Switch to normal mode"), PrintEstimatedStatistics::ETimeMode::Normal);
        break;
    }
    default : { assert(false); break; }
    }

    if (m_view_type == EViewType::ColorPrint) {
        ImGui::Spacing();
        ImGui::Dummy({ window_padding, window_padding });
        ImGui::SameLine();
        offsets = calculate_offsets({ { _u8L("Options"), { ""}}, { _u8L("Display"), {""}} }, icon_size);
        offsets[1] = std::max(predictable_icon_pos, color_print_offsets[_u8L("Display")]); // ORCA prefer predictable_icon_pos when header not reacing end
        append_headers({ {_u8L("Options"), offsets[0] }, { _u8L("Display"), offsets[1]} });
        for (auto item : options_items)
            append_option_item(item, offsets);
    }

    legend_height = ImGui::GetCurrentWindow()->Size.y;
    ImGui::Dummy({ window_padding, window_padding});
    imgui.end();
    ImGui::PopStyleColor(6);
    ImGui::PopStyleVar(2);
}

void GCodeViewer::push_combo_style()
{
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 3.0f * m_scale); // ORCA scale rounding
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f * m_scale); // ORCA scale frame size
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0,8.0));
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.0f, 0.0f, 0.0f, 0.3f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.0f, 0.0f, 0.0f, 0.3f));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.0f, 0.0f, 0.0f, 0.3f));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4(0.0f, 0.0f, 0.0f, 0.3f));
    ImGui::PushStyleColor(ImGuiCol_PopupBg, ImVec4(0.0f, 0.0f, 0.0f, 0.8f));
    ImGui::PushStyleColor(ImGuiCol_BorderActive, ImVec4(0.00f, 0.59f, 0.53f, 1.00f));
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImVec4(0.00f, 0.59f, 0.53f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_HeaderActive, ImVec4(0.00f, 0.59f, 0.53f, 1.0f));
}
void GCodeViewer::pop_combo_style()
{
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(8);
}

void GCodeViewer::render_slider(int canvas_width, int canvas_height) {
    m_moves_slider->render(canvas_width, canvas_height);
    m_layers_slider->render(canvas_width, canvas_height);
}

#if ENABLE_GCODE_VIEWER_STATISTICS
void GCodeViewer::render_statistics()
{
    static const float offset = 275.0f;

    ImGuiWrapper& imgui = *wxGetApp().imgui();

    auto add_time = [&imgui](const std::string& label, int64_t time) {
        imgui.text_colored(ImGuiWrapper::COL_ORANGE_LIGHT, label);
        ImGui::SameLine(offset);
        imgui.text(std::to_string(time) + " ms (" + get_time_dhms(static_cast<float>(time) * 0.001f) + ")");
    };

    auto add_memory = [&imgui](const std::string& label, int64_t memory) {
        auto format_string = [memory](const std::string& units, float value) {
            return std::to_string(memory) + " bytes (" +
                   Slic3r::float_to_string_decimal_point(float(memory) * value, 3)
                    + " " + units + ")";
        };

        static const float kb = 1024.0f;
        static const float inv_kb = 1.0f / kb;
        static const float mb = 1024.0f * kb;
        static const float inv_mb = 1.0f / mb;
        static const float gb = 1024.0f * mb;
        static const float inv_gb = 1.0f / gb;
        imgui.text_colored(ImGuiWrapper::COL_ORANGE_LIGHT, label);
        ImGui::SameLine(offset);
        if (static_cast<float>(memory) < mb)
            imgui.text(format_string("KB", inv_kb));
        else if (static_cast<float>(memory) < gb)
            imgui.text(format_string("MB", inv_mb));
        else
            imgui.text(format_string("GB", inv_gb));
    };

    auto add_counter = [&imgui](const std::string& label, int64_t counter) {
        imgui.text_colored(ImGuiWrapper::COL_ORANGE_LIGHT, label);
        ImGui::SameLine(offset);
        imgui.text(std::to_string(counter));
    };

    imgui.set_next_window_pos(0.5f * wxGetApp().plater()->get_current_canvas3D()->get_canvas_size().get_width(), 0.0f, ImGuiCond_Once, 0.5f, 0.0f);
    ImGui::SetNextWindowSizeConstraints({ 300.0f, 100.0f }, { 600.0f, 900.0f });
    imgui.begin(std::string("GCodeViewer Statistics"), ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoResize);
    ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());

    if (ImGui::CollapsingHeader("Time")) {
        add_time(std::string("GCodeProcessor:"), m_statistics.results_time);

        ImGui::Separator();
        add_time(std::string("Load:"), m_statistics.load_time);
        add_time(std::string("  Load vertices:"), m_statistics.load_vertices);
        add_time(std::string("  Smooth vertices:"), m_statistics.smooth_vertices);
        add_time(std::string("  Load indices:"), m_statistics.load_indices);
        add_time(std::string("Refresh:"), m_statistics.refresh_time);
        add_time(std::string("Refresh paths:"), m_statistics.refresh_paths_time);
    }

    if (ImGui::CollapsingHeader("OpenGL calls")) {
        add_counter(std::string("Multi GL_LINES:"), m_statistics.gl_multi_lines_calls_count);
        add_counter(std::string("Multi GL_TRIANGLES:"), m_statistics.gl_multi_triangles_calls_count);
        add_counter(std::string("GL_TRIANGLES:"), m_statistics.gl_triangles_calls_count);
        ImGui::Separator();
        add_counter(std::string("Instanced models:"), m_statistics.gl_instanced_models_calls_count);
        add_counter(std::string("Batched models:"), m_statistics.gl_batched_models_calls_count);
    }

    if (ImGui::CollapsingHeader("CPU memory")) {
        add_memory(std::string("GCodeProcessor results:"), m_statistics.results_size);

        ImGui::Separator();
        add_memory(std::string("Paths:"), m_statistics.paths_size);
        add_memory(std::string("Render paths:"), m_statistics.render_paths_size);
        add_memory(std::string("Models instances:"), m_statistics.models_instances_size);
    }

    if (ImGui::CollapsingHeader("GPU memory")) {
        add_memory(std::string("Vertices:"), m_statistics.total_vertices_gpu_size);
        add_memory(std::string("Indices:"), m_statistics.total_indices_gpu_size);
        add_memory(std::string("Instances:"), m_statistics.total_instances_gpu_size);
        ImGui::Separator();
        add_memory(std::string("Max VBuffer:"), m_statistics.max_vbuffer_gpu_size);
        add_memory(std::string("Max IBuffer:"), m_statistics.max_ibuffer_gpu_size);
    }

    if (ImGui::CollapsingHeader("Other")) {
        add_counter(std::string("Travel segments count:"), m_statistics.travel_segments_count);
        add_counter(std::string("Wipe segments count:"), m_statistics.wipe_segments_count);
        add_counter(std::string("Extrude segments count:"), m_statistics.extrude_segments_count);
        add_counter(std::string("Instances count:"), m_statistics.instances_count);
        add_counter(std::string("Batched count:"), m_statistics.batched_count);
        ImGui::Separator();
        add_counter(std::string("VBuffers count:"), m_statistics.vbuffers_count);
        add_counter(std::string("IBuffers count:"), m_statistics.ibuffers_count);
    }

    imgui.end();
}
#endif // ENABLE_GCODE_VIEWER_STATISTICS

void GCodeViewer::log_memory_used(const std::string& label, int64_t additional) const
{
    if (Slic3r::get_logging_level() >= 5) {
        int64_t paths_size = 0;
        int64_t render_paths_size = 0;
        for (const TBuffer& buffer : m_buffers) {
            paths_size += SLIC3R_STDVEC_MEMSIZE(buffer.paths, Path);
            render_paths_size += SLIC3R_STDUNORDEREDSET_MEMSIZE(buffer.render_paths, RenderPath);
            for (const RenderPath& path : buffer.render_paths) {
                render_paths_size += SLIC3R_STDVEC_MEMSIZE(path.sizes, unsigned int);
                render_paths_size += SLIC3R_STDVEC_MEMSIZE(path.offsets, size_t);
            }
        }
        int64_t layers_size = SLIC3R_STDVEC_MEMSIZE(m_layers.get_zs(), double);
        layers_size += SLIC3R_STDVEC_MEMSIZE(m_layers.get_endpoints(), Layers::Endpoints);
        BOOST_LOG_TRIVIAL(info) << __FUNCTION__<< boost::format("paths_size %1%, render_paths_size %2%,layers_size %3%, additional %4%\n")
            %paths_size %render_paths_size %layers_size %additional;
        BOOST_LOG_TRIVIAL(trace) << label
            << "(" << format_memsize_MB(additional + paths_size + render_paths_size + layers_size) << ");"
            << log_memory_info();
    }
}

ColorRGBA GCodeViewer::option_color(EMoveType move_type) const
{
    switch (move_type)
    {
    case EMoveType::Tool_change:  { return Options_Colors[static_cast<unsigned int>(EOptionsColors::ToolChanges)]; }
    case EMoveType::Color_change: { return Options_Colors[static_cast<unsigned int>(EOptionsColors::ColorChanges)]; }
    case EMoveType::Pause_Print:  { return Options_Colors[static_cast<unsigned int>(EOptionsColors::PausePrints)]; }
    case EMoveType::Custom_GCode: { return Options_Colors[static_cast<unsigned int>(EOptionsColors::CustomGCodes)]; }
    case EMoveType::Retract:      { return Options_Colors[static_cast<unsigned int>(EOptionsColors::Retractions)]; }
    case EMoveType::Unretract:    { return Options_Colors[static_cast<unsigned int>(EOptionsColors::Unretractions)]; }
    case EMoveType::Seam:         { return Options_Colors[static_cast<unsigned int>(EOptionsColors::Seams)]; }
    default:                      { return { 0.0f, 0.0f, 0.0f, 1.0f }; }
    }
}

} // namespace GUI
} // namespace Slic3r

