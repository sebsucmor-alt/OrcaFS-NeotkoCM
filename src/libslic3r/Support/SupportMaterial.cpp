#include "ClipperUtils.hpp"
#include "ExtrusionEntity.hpp"
#include "ExtrusionEntityCollection.hpp"
#include "Layer.hpp"
#include "Print.hpp"
#include "SupportMaterial.hpp"
#include "../InstanceContact.hpp" // NEOTKO_XOBJ_TAG s225 A3 — cross-object occupancy
#include "../Feature/Gravity/GravityFloor.hpp" // NEOTKO_GRAVITY_TAG s226 Fase 4 — real floor
#include "SupportCommon.hpp"
#include "Geometry.hpp"
#include "Point.hpp"
#include "MutablePolygon.hpp"
#include "../NeoDebug.hpp" // NEOTKO_SUPPORTZONES_TAG s284 F0 — support-zone corridor diagnostics
#include "../Model.hpp"   // NEOTKO_SUPPORTZONES_TAG s286 F2 — ModelVolume, to name a zone in the log
#include "../Feature/SupportZones/SupportZoneProbe.hpp" // NEOTKO_SUPPORTZONES_TAG s286 — shared k of §3
#include "../I18N.hpp" // NEOTKO_SUPPORTZONES_TAG s304 — el aviso de estilo va traducido
#include <limits>
#include <iomanip>
#include <sstream>

#include <cmath>
#include <numeric>
#include <memory>
#include <set>    // NEOTKO_SUPPORTZONES_TAG s299c — las claves del editor que no cuentan para la familia
#include <string>
#include <boost/log/trivial.hpp>
#include <boost/container/static_vector.hpp>

#include <tbb/parallel_for.h>
#include <tbb/spin_mutex.h>
#include <tbb/task_group.h>

// 🚨 s299c-bis — SUBIDA AQUÍ desde la mitad del fichero. `detect_contacts()` la usa para decir de
// dónde sale cada techo, y vive setecientas líneas por encima de donde estaba el #define: una
// macro sólo existe a partir de la línea en la que se define.
// Same pattern as WAVESUPPORT_LOG: no BOOST_LOG_TRIVIAL, an existing NeoDebug channel instead.
// Read it with:  ORCA_DEBUG_WAVESUPPORT=1  ->  /tmp/neotko_wavesupport.log
#define CORRIDOR_LOG(body)                                                        \
    do {                                                                          \
        if (Slic3r::NeoDebug::enabled(Slic3r::NeoDebug::WAVESUPPORT)) {           \
            std::ostringstream _ndbg_;                                            \
            _ndbg_ << std::fixed << std::setprecision(4) << body;                 \
            Slic3r::NeoDebug::write(Slic3r::NeoDebug::WAVESUPPORT, _ndbg_.str()); \
        }                                                                         \
    } while (0)

#define SUPPORT_USE_AGG_RASTERIZER

#ifdef SUPPORT_USE_AGG_RASTERIZER
    #include <agg/agg_pixfmt_gray.h>
    #include <agg/agg_renderer_scanline.h>
    #include <agg/agg_scanline_p.h>
    #include <agg/agg_rasterizer_scanline_aa.h>
    #include <agg/agg_path_storage.h>
    #include "PNGReadWrite.hpp"
#else
    #include "EdgeGrid.hpp"
#endif // SUPPORT_USE_AGG_RASTERIZER

// #define SLIC3R_DEBUG
// #define SUPPORT_TREE_DEBUG_TO_SVG
// Make assert active if SLIC3R_DEBUG
#if defined(SLIC3R_DEBUG) || defined(SUPPORT_TREE_DEBUG_TO_SVG)
    #define DEBUG
    #define _DEBUG
    #undef NDEBUG
    #include "utils.hpp"
    #include "SVG.hpp"
#endif

#ifndef SQ
#define SQ(x) ((x)*(x))
#endif

// #undef NDEBUG
#include <cassert>

namespace Slic3r {

// how much we extend support around the actual contact area
//FIXME this should be dependent on the nozzle diameter!
// BBS: change from 1.5 to 1.2
#define SUPPORT_MATERIAL_MARGIN 1.2

// Increment used to reach MARGIN in steps to avoid trespassing thin objects
#define NUM_MARGIN_STEPS 3

// Dimensions of a tree-like structure to save material
#define PILLAR_SIZE (2.5)
#define PILLAR_SPACING 10

//#define SUPPORT_SURFACES_OFFSET_PARAMETERS ClipperLib::jtMiter, 3.
//#define SUPPORT_SURFACES_OFFSET_PARAMETERS ClipperLib::jtMiter, 1.5
#define SUPPORT_SURFACES_OFFSET_PARAMETERS ClipperLib::jtSquare, 0.

static constexpr bool support_with_sheath = false;

#ifdef SLIC3R_DEBUG
const char* support_surface_type_to_color_name(const SupporLayerType surface_type)
{
    switch (surface_type) {
        case SupporLayerType::TopContact:     return "rgb(255,0,0)"; // "red";
        case SupporLayerType::TopInterface:   return "rgb(0,255,0)"; // "green";
        case SupporLayerType::Base:           return "rgb(0,0,255)"; // "blue";
        case SupporLayerType::BottomInterface:return "rgb(255,255,128)"; // yellow 
        case SupporLayerType::BottomContact:  return "rgb(255,0,255)"; // magenta
        case SupporLayerType::RaftInterface:  return "rgb(0,255,255)";
        case SupporLayerType::RaftBase:       return "rgb(128,128,128)";
        case SupporLayerType::Unknown:        return "rgb(128,0,0)"; // maroon
        default:                                            return "rgb(64,64,64)";
    };
}

Point export_support_surface_type_legend_to_svg_box_size()
{
    return Point(scale_(1.+10.*8.), scale_(3.)); 
}

void export_support_surface_type_legend_to_svg(SVG &svg, const Point &pos)
{
    // 1st row
    coord_t pos_x0 = pos(0) + scale_(1.);
    coord_t pos_x = pos_x0;
    coord_t pos_y = pos(1) + scale_(1.5);
    coord_t step_x = scale_(10.);
    svg.draw_legend(Point(pos_x, pos_y), "top contact"    , support_surface_type_to_color_name(SupporLayerType::TopContact));
    pos_x += step_x;
    svg.draw_legend(Point(pos_x, pos_y), "top iface"      , support_surface_type_to_color_name(SupporLayerType::TopInterface));
    pos_x += step_x;
    svg.draw_legend(Point(pos_x, pos_y), "base"           , support_surface_type_to_color_name(SupporLayerType::Base));
    pos_x += step_x;
    svg.draw_legend(Point(pos_x, pos_y), "bottom iface"   , support_surface_type_to_color_name(SupporLayerType::BottomInterface));
    pos_x += step_x;
    svg.draw_legend(Point(pos_x, pos_y), "bottom contact" , support_surface_type_to_color_name(SupporLayerType::BottomContact));
    // 2nd row
    pos_x = pos_x0;
    pos_y = pos(1)+scale_(2.8);
    svg.draw_legend(Point(pos_x, pos_y), "raft interface" , support_surface_type_to_color_name(SupporLayerType::RaftInterface));
    pos_x += step_x;
    svg.draw_legend(Point(pos_x, pos_y), "raft base"      , support_surface_type_to_color_name(SupporLayerType::RaftBase));
    pos_x += step_x;
    svg.draw_legend(Point(pos_x, pos_y), "unknown"        , support_surface_type_to_color_name(SupporLayerType::Unknown));
    pos_x += step_x;
    svg.draw_legend(Point(pos_x, pos_y), "intermediate"   , support_surface_type_to_color_name(SupporLayerType::Intermediate));
}

void export_print_z_polygons_to_svg(const char *path, SupportGeneratorLayer ** const layers, size_t n_layers)
{
    BoundingBox bbox;
    for (int i = 0; i < n_layers; ++ i)
        bbox.merge(get_extents(layers[i]->polygons));
    Point legend_size = export_support_surface_type_legend_to_svg_box_size();
    Point legend_pos(bbox.min(0), bbox.max(1));
    bbox.merge(Point(std::max(bbox.min(0) + legend_size(0), bbox.max(0)), bbox.max(1) + legend_size(1)));
    SVG svg(path, bbox);
    const float transparency = 0.5f;
    for (int i = 0; i < n_layers; ++ i)
        svg.draw(union_ex(layers[i]->polygons), support_surface_type_to_color_name(layers[i]->layer_type), transparency);
    for (int i = 0; i < n_layers; ++ i)
        svg.draw(to_polylines(layers[i]->polygons), support_surface_type_to_color_name(layers[i]->layer_type));
    export_support_surface_type_legend_to_svg(svg, legend_pos);
    svg.Close();
}

void export_print_z_polygons_and_extrusions_to_svg(
    const char                                      *path, 
    SupportGeneratorLayer ** const     layers, 
    size_t                                           n_layers,
    SupportLayer                                    &support_layer)
{
    BoundingBox bbox;
    for (int i = 0; i < n_layers; ++ i)
        bbox.merge(get_extents(layers[i]->polygons));
    Point legend_size = export_support_surface_type_legend_to_svg_box_size();
    Point legend_pos(bbox.min(0), bbox.max(1));
    bbox.merge(Point(std::max(bbox.min(0) + legend_size(0), bbox.max(0)), bbox.max(1) + legend_size(1)));
    SVG svg(path, bbox);
    const float transparency = 0.5f;
    for (int i = 0; i < n_layers; ++ i)
        svg.draw(union_ex(layers[i]->polygons), support_surface_type_to_color_name(layers[i]->layer_type), transparency);
    for (int i = 0; i < n_layers; ++ i)
        svg.draw(to_polylines(layers[i]->polygons), support_surface_type_to_color_name(layers[i]->layer_type));

    Polygons polygons_support, polygons_interface;
    support_layer.support_fills.polygons_covered_by_width(polygons_support, float(SCALED_EPSILON));
//    support_layer.support_interface_fills.polygons_covered_by_width(polygons_interface, SCALED_EPSILON);
    svg.draw(union_ex(polygons_support), "brown");
    svg.draw(union_ex(polygons_interface), "black");

    export_support_surface_type_legend_to_svg(svg, legend_pos);
    svg.Close();
}
#endif /* SLIC3R_DEBUG */

#ifdef SUPPORT_USE_AGG_RASTERIZER
static std::vector<unsigned char> rasterize_polygons(const Vec2i32 &grid_size, const double pixel_size, const Point &left_bottom, const Polygons &polygons)
{
    std::vector<unsigned char>                  data(grid_size.x() * grid_size.y());
    agg::rendering_buffer                       rendering_buffer(data.data(), unsigned(grid_size.x()), unsigned(grid_size.y()), grid_size.x());
    agg::pixfmt_gray8                           pixel_renderer(rendering_buffer);
    agg::renderer_base<agg::pixfmt_gray8>       raw_renderer(pixel_renderer);
    agg::renderer_scanline_aa_solid<agg::renderer_base<agg::pixfmt_gray8>> renderer(raw_renderer);
        
    renderer.color(agg::pixfmt_gray8::color_type(255));
    raw_renderer.clear(agg::pixfmt_gray8::color_type(0));

    agg::scanline_p8                            scanline;
    agg::rasterizer_scanline_aa<>               rasterizer;

    auto convert_pt = [left_bottom, pixel_size](const Point &pt) {
        return Vec2d((pt.x() - left_bottom.x()) / pixel_size, (pt.y() - left_bottom.y()) / pixel_size);
    };
    rasterizer.reset();
    for (const Polygon &polygon : polygons) {
        agg::path_storage path;
        auto it = polygon.points.begin();
        Vec2d pt_front = convert_pt(*it);
        path.move_to(pt_front.x(), pt_front.y());
        while (++ it != polygon.points.end()) {
            Vec2d pt = convert_pt(*it);
            path.line_to(pt.x(), pt.y());
        }
        path.line_to(pt_front.x(), pt_front.y());
        rasterizer.add_path(std::move(path));
    }
    agg::render_scanlines(rasterizer, scanline, renderer);
    return data;
}
// Grid has to have the boundary pixels unset.
static Polygons contours_simplified(const Vec2i32 &grid_size, const double pixel_size, Point left_bottom, const std::vector<unsigned char> &grid, coord_t offset, bool fill_holes)
{
    assert(std::abs(2 * offset) < pixel_size - 10);

    // Fill in empty cells, which have a left / right neighbor filled.
    // Fill in empty cells, which have the top / bottom neighbor filled.
    std::vector<unsigned char>        cell_inside_data;
    const std::vector<unsigned char> &cell_inside = fill_holes ? cell_inside_data : grid;
    if (fill_holes) {
        cell_inside_data = grid;
        for (int r = 1; r + 1 < grid_size.y(); ++ r) {
            for (int c = 1; c + 1 < grid_size.x(); ++ c) {
                int addr = r * grid_size.x() + c;
                if ((grid[addr - 1] != 0 && grid[addr + 1] != 0) ||
                    (grid[addr - grid_size.x()] != 0 && grid[addr + grid_size.x()] != 0))
                    cell_inside_data[addr] = true;
            }
        }
    }

    // 1) Collect the lines.
    std::vector<Line> lines;
    std::vector<std::pair<Point, int>> start_point_to_line_idx;
    for (int r = 1; r < grid_size.y(); ++ r) {
        for (int c = 1; c < grid_size.x(); ++ c) {
            int  addr    = r * grid_size.x() + c;
            bool left    = cell_inside[addr - 1] != 0;
            bool top     = cell_inside[addr - grid_size.x()] != 0;
            bool current = cell_inside[addr] != 0;
            if (left != current) {
                lines.push_back(
                    left ? 
                        Line(Point(c, r+1), Point(c, r  )) : 
                        Line(Point(c, r  ), Point(c, r+1)));
                start_point_to_line_idx.emplace_back(lines.back().a, int(lines.size()) - 1);
            }
            if (top != current) {
                lines.push_back(
                    top ? 
                        Line(Point(c  , r), Point(c+1, r)) :
                        Line(Point(c+1, r), Point(c  , r))); 
                start_point_to_line_idx.emplace_back(lines.back().a, int(lines.size()) - 1);
            }
        }
    }
    std::sort(start_point_to_line_idx.begin(), start_point_to_line_idx.end(), [](const auto &l, const auto &r){ return l.first < r.first; });

    // 2) Chain the lines.
    std::vector<char> line_processed(lines.size(), false);
    Polygons out;
    for (int i_candidate = 0; i_candidate < int(lines.size()); ++ i_candidate) {
        if (line_processed[i_candidate])
            continue;
        Polygon poly;
        line_processed[i_candidate] = true;
        poly.points.push_back(lines[i_candidate].b);
        int i_line_current = i_candidate;
        for (;;) {
            auto line_range = std::equal_range(std::begin(start_point_to_line_idx), std::end(start_point_to_line_idx), 
                std::make_pair(lines[i_line_current].b, 0), [](const auto& l, const auto& r) { return l.first < r.first; });
            // The interval has to be non empty, there shall be at least one line continuing the current one.
            assert(line_range.first != line_range.second);
            int i_next = -1;
            for (auto it = line_range.first; it != line_range.second; ++ it) {
                if (it->second == i_candidate) {
                    // closing the loop.
                    goto end_of_poly;
                }
                if (line_processed[it->second])
                    continue;
                if (i_next == -1) {
                    i_next = it->second;
                } else {
                    // This is a corner, where two lines meet exactly. Pick the line, which encloses a smallest angle with
                    // the current edge.
                    const Line &line_current = lines[i_line_current];
                    const Line &line_next = lines[it->second];
                    const Vector v1 = line_current.vector();
                    const Vector v2 = line_next.vector();
                    int64_t cross = int64_t(v1(0)) * int64_t(v2(1)) - int64_t(v2(0)) * int64_t(v1(1));
                    if (cross > 0) {
                        // This has to be a convex right angle. There is no better next line.
                        i_next = it->second;
                        break;
                    }
                }
            }
            line_processed[i_next] = true;
            i_line_current = i_next;
            poly.points.push_back(lines[i_line_current].b);
        }
    end_of_poly:
        out.push_back(std::move(poly));
    }

    // 3) Scale the polygons back into world, shrink slightly and remove collinear points.
    for (Polygon &poly : out) {
        for (Point &p : poly.points) {
#if 0
            p.x() = (p.x() + 1) * pixel_size + left_bottom.x();
            p.y() = (p.y() + 1) * pixel_size + left_bottom.y();
#else
            p *= pixel_size;
            p += left_bottom;
#endif
        }
        // Shrink the contour slightly, so if the same contour gets discretized and simplified again, one will get the same result.
        // Remove collinear points.
        Points pts;
        pts.reserve(poly.points.size());
        for (size_t j = 0; j < poly.points.size(); ++ j) {
            size_t j0 = (j == 0) ? poly.points.size() - 1 : j - 1;
            size_t j2 = (j + 1 == poly.points.size()) ? 0 : j + 1;
            Point  v  = poly.points[j2] - poly.points[j0];
            if (v(0) != 0 && v(1) != 0) {
                // This is a corner point. Copy it to the output contour.
                Point p = poly.points[j];
                p(1) += (v(0) < 0) ? - offset : offset;
                p(0) += (v(1) > 0) ? - offset : offset;
                pts.push_back(p);
            } 
        }
        poly.points = std::move(pts);
    }
    return out;
}
#endif // SUPPORT_USE_AGG_RASTERIZER

PrintObjectSupportMaterial::PrintObjectSupportMaterial(const PrintObject *object, const SlicingParameters &slicing_params) :
    m_print_config          (&object->print()->config()),
    m_object_config         (&object->config()),
    m_slicing_params        (slicing_params),
    m_support_params        (*object),
	m_object                (object)
{
}

// Using the std::deque as an allocator.
inline SupportGeneratorLayer& layer_allocate(
    std::deque<SupportGeneratorLayer> &layer_storage, 
    SupporLayerType      layer_type)
{ 
    layer_storage.push_back(SupportGeneratorLayer());
    layer_storage.back().layer_type = layer_type;
    return layer_storage.back();
}

inline SupportGeneratorLayer& layer_allocate(
    std::deque<SupportGeneratorLayer> &layer_storage,
    tbb::spin_mutex                                 &layer_storage_mutex,
    SupporLayerType      layer_type)
{ 
    layer_storage_mutex.lock();
    layer_storage.push_back(SupportGeneratorLayer());
    SupportGeneratorLayer *layer_new = &layer_storage.back();
    layer_storage_mutex.unlock();
    layer_new->layer_type = layer_type;
    return *layer_new;
}

inline void layers_append(SupportGeneratorLayersPtr &dst, const SupportGeneratorLayersPtr &src)
{
    dst.insert(dst.end(), src.begin(), src.end());
}

// Support layer that is covered by some form of dense interface.
static constexpr const std::initializer_list<SupporLayerType> support_types_interface { 
    SupporLayerType::RaftInterface, SupporLayerType::BottomContact, SupporLayerType::BottomInterface, SupporLayerType::TopContact, SupporLayerType::TopInterface
};

void PrintObjectSupportMaterial::generate(PrintObject &object)
{
    BOOST_LOG_TRIVIAL(info) << "Support generator - Start";

    // NEOTKO_XOBJ_TAG s225 A3 — build the cross-object occupancy once (empty when the
    // PerObject Support toggle is off), consumed in trim_support_layers_by_object.
    m_neighbor_occupancy = InstanceContact::neighbor_occupancy(object);

    // NEOTKO_SUPPORTZONES_TAG s304 — EL AVISO, Y POR QUE ES UN AVISO Y NO UN VETO.
    //
    // Con zonas de soporte pintadas y un estilo distinto de Snug, la columna sale CUANTIZADA A
    // CELDAS de la rejilla (`support_base_pattern_spacing` + el ancho de linea): el tronco baja a
    // saltos de celda en vez de deslizar (T6) y ninguna columna puede salir mas fina que una celda
    // entera, o sea unos 2,8 mm con los ajustes por defecto y 5,3 mm con `spacing` a 5. Eso son
    // paredes de soporte donde no hacen falta, y eso es hilo.
    //
    // 🔑 Decision del dueño (s304, con las tres tandas ya impresas a la vista): NO se veta y NO se
    // fuerza Snug por detras. Grid puede interesar para ciertos diseños y las estructuras se
    // reconstruyen solas; lo que hace falta es que el usuario lo sepa antes de darle a imprimir.
    // Forzar el estilo a su espalda seria decidir por el con la excusa de protegerle.
    //
    // ⚠️ El gate es el MISMO que decide si hay corredor —volumenes de tipo SUPPORT_ENFORCER— y se
    // cuenta a mano en vez de llamar a `slice_support_enforcers_per_zone()`: esa funcion REBANA
    // mallas, no esta cacheada, y llamarla aqui solo para contar seria pagar el rebanado dos veces.
    // Es literalmente el mismo early-out que ella usa por dentro.
    if (m_object_config->support_style.value != smsSnug) {
        size_t n_enforcers = 0;
        if (const ModelObject *mo = object.model_object())
            for (const ModelVolume *v : mo->volumes)
                if (v->type() == ModelVolumeType::SUPPORT_ENFORCER)
                    ++ n_enforcers;
        if (n_enforcers > 0)
            // `_u8L()` y no `L()`: lo trae ya `I18N.hpp`, devuelve el `std::string` traducido y
            // es lo que usa `Print.cpp` para los avisos de esta misma clase. Definir aqui la macro
            // `L` seria una trampa: por debajo de este punto el fichero todavia hace `#include` de
            // agg y de PNGReadWrite.
            object.push_support_zone_style_warning(
                _u8L("Support zones: Grid and Default support styles are NOT recommended, "
                     "they will create print issues. Check the G-code before printing. "
                     "Snug is the recommended style for painted support zones."));
    }

    coordf_t max_object_layer_height = 0.;
    for (size_t i = 0; i < object.layer_count(); ++ i)
        max_object_layer_height = std::max(max_object_layer_height, object.layers()[i]->height);

    // Layer instances will be allocated by std::deque and they will be kept until the end of this function call.
    // The layers will be referenced by various LayersPtr (of type std::vector<Layer*>)
    SupportGeneratorLayerStorage layer_storage;

    BOOST_LOG_TRIVIAL(info) << "Support generator - Creating top contacts";

    // Per object layer projection of the object below the layer into print bed.
    std::vector<Polygons> buildplate_covered = this->buildplate_covered(object);

    // Determine the top contact surfaces of the support, defined as:
    // contact = overhangs - clearance + margin
    // This method is responsible for identifying what contact surfaces
    // should the support material expose to the object in order to guarantee
    // that it will be effective, regardless of how it's built below.
    // If raft is to be generated, the 1st top_contact layer will contain the 1st object layer silhouette without holes.
    SupportGeneratorLayersPtr top_contacts = this->top_contact_layers(object, buildplate_covered, layer_storage);
    if (top_contacts.empty())
        // Nothing is supported, no supports are generated.
        return;

    if (object.print()->canceled())
        return;

#ifdef SLIC3R_DEBUG
    static int iRun = 0;
    iRun ++;
    for (const SupportGeneratorLayer *layer : top_contacts)
        Slic3r::SVG::export_expolygons(
            debug_out_path("support-top-contacts-%d-%lf.svg", iRun, layer->print_z), 
            union_ex(layer->polygons));
#endif /* SLIC3R_DEBUG */

    BOOST_LOG_TRIVIAL(info) << "Support generator - Creating bottom contacts";

    // Determine the bottom contact surfaces of the supports over the top surfaces of the object.
    // Depending on whether the support is soluble or not, the contact layer thickness is decided.
    // layer_support_areas contains the per object layer support areas. These per object layer support areas
    // may get merged and trimmed by this->generate_base_layers() if the support layers are not synchronized with object layers.
    std::vector<Polygons> layer_support_areas;
    SupportGeneratorLayersPtr bottom_contacts = this->bottom_contact_layers_and_layer_support_areas(
        object, top_contacts, buildplate_covered,
        layer_storage, layer_support_areas);

    if (object.print()->canceled())
        return;

#ifdef SLIC3R_DEBUG
    for (size_t layer_id = 0; layer_id < object.layers().size(); ++ layer_id)
        Slic3r::SVG::export_expolygons(
            debug_out_path("support-areas-%d-%lf.svg", iRun, object.layers()[layer_id]->print_z), 
            union_ex(layer_support_areas[layer_id]));
#endif /* SLIC3R_DEBUG */

    BOOST_LOG_TRIVIAL(info) << "Support generator - Creating intermediate layers - indices";

    // Allocate empty layers between the top / bottom support contact layers
    // as placeholders for the base and intermediate support layers.
    // The layers may or may not be synchronized with the object layers, depending on the configuration.
    // For example, a single nozzle multi material printing will need to generate a waste tower, which in turn
    // wastes less material, if there are as little tool changes as possible.
    SupportGeneratorLayersPtr intermediate_layers = this->raft_and_intermediate_support_layers(
        object, bottom_contacts, top_contacts, layer_storage);

    this->trim_support_layers_by_object(object, top_contacts, m_slicing_params.gap_support_object, m_slicing_params.gap_object_support, m_support_params.gap_xy);

#ifdef SLIC3R_DEBUG
    for (const SupportGeneratorLayer *layer : top_contacts)
        Slic3r::SVG::export_expolygons(
            debug_out_path("support-top-contacts-trimmed-by-object-%d-%lf.svg", iRun, layer->print_z), 
            union_ex(layer->polygons));
#endif

    BOOST_LOG_TRIVIAL(info) << "Support generator - Creating base layers";

    // Fill in intermediate layers between the top / bottom support contact layers, trim them by the object.
    this->generate_base_layers(object, bottom_contacts, top_contacts, intermediate_layers, layer_support_areas);

#ifdef SLIC3R_DEBUG
    for (SupportGeneratorLayersPtr::const_iterator it = intermediate_layers.begin(); it != intermediate_layers.end(); ++ it)
        Slic3r::SVG::export_expolygons(
            debug_out_path("support-base-layers-%d-%lf.svg", iRun, (*it)->print_z), 
            union_ex((*it)->polygons));
#endif /* SLIC3R_DEBUG */

    BOOST_LOG_TRIVIAL(info) << "Support generator - Trimming top contacts by bottom contacts";

    // Because the top and bottom contacts are thick slabs, they may overlap causing over extrusion 
    // and unwanted strong bonds to the object.
    // Rather trim the top contacts by their overlapping bottom contacts to leave a gap instead of over extruding
    // top contacts over the bottom contacts.
    this->trim_top_contacts_by_bottom_contacts(object, bottom_contacts, top_contacts);


    BOOST_LOG_TRIVIAL(info) << "Support generator - Creating interfaces";

    // Propagate top / bottom contact layers to generate interface layers 
    // and base interface layers (for soluble interface / non souble base only)
	SupportGeneratorLayersPtr empty_layers;
    auto [interface_layers, base_interface_layers] = generate_interface_layers(*m_object_config, m_support_params, bottom_contacts, top_contacts, empty_layers, empty_layers, intermediate_layers, layer_storage);


    BOOST_LOG_TRIVIAL(info) << "Support generator - Creating raft";

    // If raft is to be generated, the 1st top_contact layer will contain the 1st object layer silhouette with holes filled.
    // There is also a 1st intermediate layer containing bases of support columns.
    // Inflate the bases of the support columns and create the raft base under the object.
    SupportGeneratorLayersPtr raft_layers = generate_raft_base(object, m_support_params, m_slicing_params, top_contacts, interface_layers, base_interface_layers, intermediate_layers, layer_storage);

    if (object.print()->canceled())
        return;

#ifdef SLIC3R_DEBUG
    for (const SupportGeneratorLayer *l : interface_layers)
        Slic3r::SVG::export_expolygons(
            debug_out_path("support-interface-layers-%d-%lf.svg", iRun, l->print_z), 
            union_ex(l->polygons));
    for (const SupportGeneratorLayer *l : base_interface_layers)
        Slic3r::SVG::export_expolygons(
            debug_out_path("support-base-interface-layers-%d-%lf.svg", iRun, l->print_z), 
            union_ex(l->polygons));
#endif // SLIC3R_DEBUG

/*
    // Clip with the pillars.
    if (! shape.empty()) {
        this->clip_with_shape(interface, shape);
        this->clip_with_shape(base, shape);
    }
*/

    BOOST_LOG_TRIVIAL(info) << "Support generator - Creating layers";

// For debugging purposes, one may want to show only some of the support extrusions.
//    raft_layers.clear();
//    bottom_contacts.clear();
//    top_contacts.clear();
//    intermediate_layers.clear();
//    interface_layers.clear();

    // NEOTKO_SUPPORTZONES_TAG s343e — LOS CORTES, restados de TODAS las capas de soporte.
    //
    // 🔑 Un bloqueador de Orca sólo quita semillas (voladizos y techos): una columna que baja desde
    // arriba lo atraviesa, porque para entonces ya es soporte y nadie vuelve a mirarlo. Un corte
    // (SUPPORT_BLOCKER con `neotko_support_cut`) se resta aquí, en el último punto en que el soporte
    // todavía son polígonos por capa — contacto, interfaz, base, raft — y antes de las trayectorias.
    // La capa de objeto se busca por `print_z`: las de soporte no están sincronizadas con las del
    // objeto (se funden y recortan en generate_base_layers).
    {
        const std::vector<Polygons> cutters = object.slice_support_cutters();
        if (! cutters.empty() && object.layer_count() > 0) {
            std::vector<double> obj_z;
            obj_z.reserve(object.layer_count());
            for (const Layer *l : object.layers())
                obj_z.push_back(l->print_z);
            auto cut_one = [&](SupportGeneratorLayer *sl) {
                if (sl == nullptr || sl->polygons.empty())
                    return;
                // La capa de objeto que contiene la mitad de la capa de soporte.
                const double zmid = sl->print_z - 0.5 * sl->height;
                auto it = std::lower_bound(obj_z.begin(), obj_z.end(), zmid);
                if (it == obj_z.end())
                    it = std::prev(obj_z.end());
                const size_t idx = size_t(it - obj_z.begin());
                if (idx >= cutters.size() || cutters[idx].empty())
                    return;
                const double before = area(sl->polygons);
                sl->polygons = diff(sl->polygons, cutters[idx]);
                const double removed = before - area(sl->polygons);
                if (removed > 0. && Slic3r::NeoDebug::enabled(Slic3r::NeoDebug::WAVESUPPORT)) {
                    std::ostringstream o;
                    o << std::fixed << std::setprecision(3) << "[CUT] capa_objeto=" << idx
                      << " z=" << sl->print_z << " quitado=" << unscale<double>(unscale<double>(removed)) << "mm2";
                    Slic3r::NeoDebug::write(Slic3r::NeoDebug::WAVESUPPORT, o.str());
                }
            };
            for (SupportGeneratorLayersPtr *v : { &raft_layers, &bottom_contacts, &top_contacts, &intermediate_layers,
                                                  &interface_layers, &base_interface_layers })
                for (SupportGeneratorLayer *sl : *v)
                    cut_one(sl);
        }
    }

#ifdef SLIC3R_DEBUG
    SupportGeneratorLayersPtr layers_sorted =
#endif // SLIC3R_DEBUG
    generate_support_layers(object, raft_layers, bottom_contacts, top_contacts, intermediate_layers, interface_layers, base_interface_layers);

    BOOST_LOG_TRIVIAL(info) << "Support generator - Generating tool paths";

#if 0 // #ifdef SLIC3R_DEBUG
    {
        size_t layer_id = 0;
        for (int i = 0; i < int(layers_sorted.size());) {
            // Find the last layer with roughly the same print_z, find the minimum layer height of all.
            // Due to the floating point inaccuracies, the print_z may not be the same even if in theory they should.
            int j = i + 1;
            coordf_t zmax = layers_sorted[i]->print_z + EPSILON;
            bool empty = true;
            for (; j < layers_sorted.size() && layers_sorted[j]->print_z <= zmax; ++j)
                if (!layers_sorted[j]->polygons.empty())
                    empty = false;
            if (!empty) {
                export_print_z_polygons_to_svg(
                    debug_out_path("support-%d-%lf-before.svg", iRun, layers_sorted[i]->print_z).c_str(),
                    layers_sorted.data() + i, j - i);
                export_print_z_polygons_and_extrusions_to_svg(
                    debug_out_path("support-w-fills-%d-%lf-before.svg", iRun, layers_sorted[i]->print_z).c_str(),
                    layers_sorted.data() + i, j - i,
                    *object.support_layers()[layer_id]);
                ++layer_id;
            }
            i = j;
        }
    }
#endif /* SLIC3R_DEBUG */

    // Generate the actual toolpaths and save them into each layer.
    // s286c F4: el objeto se pasa SÓLO aquí, en el generador clásico, y sólo para que el reparto por
    // familia pueda preguntar por sus áreas. Con una familia (el caso normal) no cambia nada.
    generate_support_toolpaths(object.support_layers(), *m_object_config, m_support_params, m_slicing_params, raft_layers, bottom_contacts, top_contacts, intermediate_layers, interface_layers, base_interface_layers, &object);

#ifdef SLIC3R_DEBUG
    {
        size_t layer_id = 0;
        for (int i = 0; i < int(layers_sorted.size());) {
            // Find the last layer with roughly the same print_z, find the minimum layer height of all.
            // Due to the floating point inaccuracies, the print_z may not be the same even if in theory they should.
            int j = i + 1;
            coordf_t zmax = layers_sorted[i]->print_z + EPSILON;
            bool empty = true;
            for (; j < layers_sorted.size() && layers_sorted[j]->print_z <= zmax; ++j)
                if (! layers_sorted[j]->polygons.empty())
                    empty = false;
            if (! empty) {
                export_print_z_polygons_to_svg(
                    debug_out_path("support-%d-%lf.svg", iRun, layers_sorted[i]->print_z).c_str(),
                    layers_sorted.data() + i, j - i);
                export_print_z_polygons_and_extrusions_to_svg(
                    debug_out_path("support-w-fills-%d-%lf.svg", iRun, layers_sorted[i]->print_z).c_str(),
                    layers_sorted.data() + i, j - i,
                    *object.support_layers()[layer_id]);
                ++layer_id;
            }
            i = j;
        }
    }
#endif /* SLIC3R_DEBUG */

    BOOST_LOG_TRIVIAL(info) << "Support generator - End";
}

// Collect all polygons of all regions in a layer with a given surface type.
Polygons collect_region_slices_by_type(const Layer &layer, SurfaceType surface_type)
{
    // 1) Count the new polygons first.
    size_t n_polygons_new = 0;
    for (const LayerRegion *region : layer.regions())
        for (const Surface &surface : region->slices.surfaces)
            if (surface.surface_type == surface_type)
                n_polygons_new += surface.expolygon.holes.size() + 1;
    // 2) Collect the new polygons.
    Polygons out;
    out.reserve(n_polygons_new);
    for (const LayerRegion *region : layer.regions())
        for (const Surface &surface : region->slices.surfaces)
            if (surface.surface_type == surface_type)
                polygons_append(out, surface.expolygon);
    return out;
}

// Collect outer contours of all slices of this layer.
// This is useful for calculating the support base with holes filled.
Polygons collect_slices_outer(const Layer &layer)
{
    Polygons out;
    out.reserve(out.size() + layer.lslices.size());
    for (const ExPolygon &expoly : layer.lslices)
        out.emplace_back(expoly.contour);
    return out;
}

struct SupportGridParams {
    SupportGridParams(const PrintObjectConfig &object_config, const Flow &support_material_flow) :
        style(object_config.support_style.value),
        grid_resolution(object_config.support_base_pattern_spacing.value + support_material_flow.spacing()),
        support_angle(Geometry::deg2rad(object_config.support_angle.value)),
        extrusion_width(support_material_flow.spacing()),
        //support_closing_radius(object_config.support_closing_radius.value),
        support_closing_radius(2.0),
        expansion_to_slice(coord_t(support_material_flow.scaled_spacing() / 2 + 5)),
        expansion_to_propagate(-3) {}

    SupportMaterialStyle    style;
    double                  grid_resolution;
    double                  support_angle;
    double                  extrusion_width;
    double                  support_closing_radius;
    coord_t                 expansion_to_slice;
    coord_t                 expansion_to_propagate;
};

class SupportGridPattern
{
public:
    SupportGridPattern(
        // Support islands, to be stretched into a grid. Already trimmed with min(lower_layer_offset, m_gap_xy)
        const Polygons          *support_polygons, 
        // Trimming polygons, to trim the stretched support islands. support_polygons were already trimmed with trimming_polygons.
        const Polygons          *trimming_polygons,
        const SupportGridParams &params) :
        m_style(params.style),
        m_support_polygons(support_polygons), m_trimming_polygons(trimming_polygons),
        m_support_spacing(params.grid_resolution), m_support_angle(params.support_angle),
        m_extrusion_width(params.extrusion_width),
        m_support_material_closing_radius(params.support_closing_radius)
    {
        if (m_style == smsDefault) m_style = smsGrid;
        if (std::set<SupportMaterialStyle>{smsTreeSlim, smsTreeStrong, smsTreeHybrid, smsTreeOrganic}.count(m_style))
            m_style = smsGrid;
        switch (m_style) {
        case smsGrid:
        {
            // Prepare the grid data, it will be reused when extracting support structures.
            if (m_support_angle != 0.) {
                // Create a copy of the rotated contours.
                m_support_polygons_rotated  = *support_polygons;
                m_trimming_polygons_rotated = *trimming_polygons;
                m_support_polygons  = &m_support_polygons_rotated;
                m_trimming_polygons = &m_trimming_polygons_rotated;
                polygons_rotate(m_support_polygons_rotated, - params.support_angle);
                polygons_rotate(m_trimming_polygons_rotated, - params.support_angle);
            }

            // Resolution of the sparse support grid.
            coord_t grid_resolution = coord_t(scale_(m_support_spacing));
            BoundingBox bbox = get_extents(*m_support_polygons);
            bbox.offset(20);
            // Align the bounding box with the sparse support grid.
            bbox.align_to_grid(grid_resolution);

    #ifdef SUPPORT_USE_AGG_RASTERIZER
            m_bbox       = bbox;
            // Oversample the grid to avoid leaking of supports through or around the object walls.
            int extrusion_width_scaled = scale_(params.extrusion_width);
            int oversampling = std::clamp(int(scale_(m_support_spacing) / (extrusion_width_scaled + 100)), 1, 8);
            m_pixel_size = std::max<double>(extrusion_width_scaled + 21, scale_(m_support_spacing / oversampling));
            // Add one empty column / row boundaries.
            m_bbox.offset(m_pixel_size);
            // Grid size fitting the support polygons plus one pixel boundary around the polygons.
            Vec2i32 grid_size_raw(int(ceil((m_bbox.max.x() - m_bbox.min.x()) / m_pixel_size)),
                                int(ceil((m_bbox.max.y() - m_bbox.min.y()) / m_pixel_size)));
            // Overlay macro blocks of (oversampling x oversampling) over the grid.
            Vec2i32 grid_blocks((grid_size_raw.x() + oversampling - 1 - 2) / oversampling, 
                              (grid_size_raw.y() + oversampling - 1 - 2) / oversampling);
            // and resize the grid to fit the macro blocks + one pixel boundary.
            m_grid_size = grid_blocks * oversampling + Vec2i32(2, 2);
            assert(m_grid_size.x() >= grid_size_raw.x());
            assert(m_grid_size.y() >= grid_size_raw.y());
            m_grid2 = rasterize_polygons(m_grid_size, m_pixel_size, m_bbox.min, *m_support_polygons);

            seed_fill_block(m_grid2, m_grid_size,
                dilate_trimming_region(rasterize_polygons(m_grid_size, m_pixel_size, m_bbox.min, *m_trimming_polygons), m_grid_size),
                grid_blocks, oversampling);

    #ifdef SLIC3R_DEBUG
            {
                static int irun;
                Slic3r::png::write_gray_to_file_scaled(debug_out_path("support-rasterizer-%d.png", irun++), m_grid_size.x(), m_grid_size.y(), m_grid2.data(), 4);
            }
    #endif // SLIC3R_DEBUG

    #else // SUPPORT_USE_AGG_RASTERIZER
            // Create an EdgeGrid, initialize it with projection, initialize signed distance field.
            m_grid.set_bbox(bbox);
            m_grid.create(*m_support_polygons, grid_resolution);
    #if 0
            if (m_grid.has_intersecting_edges()) {
                // EdgeGrid fails to produce valid signed distance function for self-intersecting polygons.
                m_support_polygons_rotated = simplify_polygons(*m_support_polygons);
                m_support_polygons = &m_support_polygons_rotated;
                m_grid.set_bbox(bbox);
                m_grid.create(*m_support_polygons, grid_resolution);
    //            assert(! m_grid.has_intersecting_edges());
                printf("SupportGridPattern: fixing polygons with intersection %s\n",
                    m_grid.has_intersecting_edges() ? "FAILED" : "SUCCEEDED");
            }
    #endif
            m_grid.calculate_sdf();
    #endif // SUPPORT_USE_AGG_RASTERIZER
            break;
        }

        case smsSnug:
        default:
            // nothing to prepare
            break;
        }
    }

    // Extract polygons from the grid, offsetted by offset_in_grid,
    // and trim the extracted polygons by trimming_polygons.
    // Trimming by the trimming_polygons may split the extracted polygons into pieces.
    // Remove all the pieces, which do not contain any of the island_samples.
    Polygons extract_support(const coord_t offset_in_grid, bool fill_holes
#ifdef SLIC3R_DEBUG
        , const char *step_name, int iRun, size_t layer_id, double print_z
#endif
        )
    {
        switch (m_style) {
        case smsTreeSlim:
        case smsTreeStrong:
        case smsTreeHybrid:
        case smsTreeOrganic:
            assert(false);
            //[[fallthrough]];
            return Polygons();
        case smsGrid:
        {
    #ifdef SUPPORT_USE_AGG_RASTERIZER
            Polygons support_polygons_simplified = contours_simplified(m_grid_size, m_pixel_size, m_bbox.min, m_grid2, offset_in_grid, fill_holes);
    #else // SUPPORT_USE_AGG_RASTERIZER
            // Generate islands, so each island may be tested for overlap with island_samples.
            assert(std::abs(2 * offset_in_grid) < m_grid.resolution());
            Polygons support_polygons_simplified = m_grid.contours_simplified(offset_in_grid, fill_holes);
    #endif // SUPPORT_USE_AGG_RASTERIZER

            ExPolygons islands = diff_ex(support_polygons_simplified, *m_trimming_polygons);

            // Extract polygons, which contain some of the island_samples.
            Polygons out;

            // Sample a single point per input support polygon, keep it as a reference to maintain corresponding
            // polygons if ever these polygons get split into parts by the trimming polygons.
            // As offset_in_grid may be negative, m_support_polygons may stick slightly outside of islands.
            // Trim ti with islands.
            Points samples = island_samples(
                offset_in_grid > 0 ? 
                    // Expanding, thus m_support_polygons are all inside islands.
                    union_ex(*m_support_polygons) :
                    // Shrinking, thus m_support_polygons may be trimmed a tiny bit by islands.
                    intersection_ex(*m_support_polygons, islands));

            std::vector<std::pair<Point,bool>> samples_inside;
            for (ExPolygon &island : islands) {
                BoundingBox bbox = get_extents(island.contour);
                // Samples are sorted lexicographically.
                auto it_lower = std::lower_bound(samples.begin(), samples.end(), Point(bbox.min - Point(1, 1)));
                auto it_upper = std::upper_bound(samples.begin(), samples.end(), Point(bbox.max + Point(1, 1)));
                samples_inside.clear();
                for (auto it = it_lower; it != it_upper; ++ it)
                    if (bbox.contains(*it))
                        samples_inside.push_back(std::make_pair(*it, false));
                if (! samples_inside.empty()) {
                    // For all samples_inside count the boundary crossing.
                    for (size_t i_contour = 0; i_contour <= island.holes.size(); ++ i_contour) {
                        Polygon &contour = (i_contour == 0) ? island.contour : island.holes[i_contour - 1];
                        Points::const_iterator i = contour.points.begin();
                        Points::const_iterator j = contour.points.end() - 1;
                        for (; i != contour.points.end(); j = i ++) {
                            //FIXME this test is not numerically robust. Particularly, it does not handle horizontal segments at y == point(1) well.
                            // Does the ray with y == point(1) intersect this line segment?
                            for (auto &sample_inside : samples_inside) {
                                if (((*i)(1) > sample_inside.first(1)) != ((*j)(1) > sample_inside.first(1))) {
                                    double x1 = (double)sample_inside.first(0);
                                    double x2 = (double)(*i)(0) + (double)((*j)(0) - (*i)(0)) * (double)(sample_inside.first(1) - (*i)(1)) / (double)((*j)(1) - (*i)(1));
                                    if (x1 < x2)
                                        sample_inside.second = !sample_inside.second;
                                }
                            }
                        }
                    }
                    // If any of the sample is inside this island, add this island to the output.
                    for (auto &sample_inside : samples_inside)
                        if (sample_inside.second) {
                            polygons_append(out, std::move(island));
                            island.clear();
                            break;
                        }
                }
            }

    #ifdef SLIC3R_DEBUG
            BoundingBox bbox = get_extents(*m_trimming_polygons);
            if (! islands.empty())
                bbox.merge(get_extents(islands));
            if (!out.empty())
                bbox.merge(get_extents(out));
            if (!support_polygons_simplified.empty())
                bbox.merge(get_extents(support_polygons_simplified));
            SVG svg(debug_out_path("extract_support_from_grid_trimmed-%s-%d-%d-%lf.svg", step_name, iRun, layer_id, print_z).c_str(), bbox);
            if (svg.is_opened()) {
                svg.draw(union_ex(support_polygons_simplified), "gray", 0.25f);
                svg.draw(islands, "red", 0.5f);
                svg.draw(union_ex(out), "green", 0.5f);
                svg.draw(union_ex(*m_support_polygons), "blue", 0.5f);
                svg.draw_outline(islands, "red", "red", scale_(0.05));
                svg.draw_outline(union_ex(out), "green", "green", scale_(0.05));
                svg.draw_outline(union_ex(*m_support_polygons), "blue", "blue", scale_(0.05));
                for (const Point& pt : samples)
                    svg.draw(pt, "black", coord_t(scale_(0.15)));
                svg.Close();
            }
    #endif /* SLIC3R_DEBUG */

            if (m_support_angle != 0.)
                polygons_rotate(out, m_support_angle);
            return out;
        }
        case smsSnug:
            // Merge the support polygons by applying morphological closing and inwards smoothing.
            auto closing_distance   = scaled<float>(m_support_material_closing_radius);
            auto smoothing_distance = scaled<float>(m_extrusion_width);
#ifdef SLIC3R_DEBUG
            SVG::export_expolygons(debug_out_path("extract_support_from_grid_trimmed-%s-%d-%d-%lf.svg", step_name, iRun, layer_id, print_z),
                { { { diff_ex(expand(*m_support_polygons, closing_distance), closing(*m_support_polygons, closing_distance, SUPPORT_SURFACES_OFFSET_PARAMETERS)) }, { "closed", "blue",   0.5f } },
                  { { union_ex(smooth_outward(closing(*m_support_polygons, closing_distance, SUPPORT_SURFACES_OFFSET_PARAMETERS), smoothing_distance)) },           { "regularized", "red", "black", "", scaled<coord_t>(0.1f), 0.5f } },
                  { { union_ex(*m_support_polygons) },                                                                                                              { "src",   "green",  0.5f } },
                });
#endif /* SLIC3R_DEBUG */
            //FIXME do we want to trim with the object here? On one side the columns will be thinner, on the other side support interfaces may disappear for snug supports.
            // return diff(smooth_outward(closing(*m_support_polygons, closing_distance, SUPPORT_SURFACES_OFFSET_PARAMETERS), smoothing_distance), *m_trimming_polygons);
            return smooth_outward(closing(*m_support_polygons, closing_distance, SUPPORT_SURFACES_OFFSET_PARAMETERS), smoothing_distance);
        }
        assert(false);
        return Polygons();
    }

#if defined(SLIC3R_DEBUG) && ! defined(SUPPORT_USE_AGG_RASTERIZER)
    void serialize(const std::string &path)
    {
        FILE *file = ::fopen(path.c_str(), "wb");
        ::fwrite(&m_support_spacing, 8, 1, file);
        ::fwrite(&m_support_angle, 8, 1, file);
        uint32_t n_polygons = m_support_polygons->size();
        ::fwrite(&n_polygons, 4, 1, file);
        for (uint32_t i = 0; i < n_polygons; ++ i) {
            const Polygon &poly = (*m_support_polygons)[i];
            uint32_t n_points = poly.size();
            ::fwrite(&n_points, 4, 1, file);
            for (uint32_t j = 0; j < n_points; ++ j) {
                const Point &pt = poly.points[j];
                ::fwrite(&pt.x(), sizeof(coord_t), 1, file);
                ::fwrite(&pt.y(), sizeof(coord_t), 1, file);
            }
        }
        n_polygons = m_trimming_polygons->size();
        ::fwrite(&n_polygons, 4, 1, file);
        for (uint32_t i = 0; i < n_polygons; ++ i) {
            const Polygon &poly = (*m_trimming_polygons)[i];
            uint32_t n_points = poly.size();
            ::fwrite(&n_points, 4, 1, file);
            for (uint32_t j = 0; j < n_points; ++ j) {
                const Point &pt = poly.points[j];
                ::fwrite(&pt.x(), sizeof(coord_t), 1, file);
                ::fwrite(&pt.y(), sizeof(coord_t), 1, file);
            }
        }
        ::fclose(file);
    }

    static SupportGridPattern deserialize(const std::string &path, int which = -1)
    {
        SupportGridPattern out;
        out.deserialize_(path, which);
        return out;
    }

    // Deserialization constructor
    bool deserialize_(const std::string &path, int which = -1)
    {
        FILE *file = ::fopen(path.c_str(), "rb");
        if (file == nullptr)
            return false;

        m_support_polygons = &m_support_polygons_deserialized;
        m_trimming_polygons = &m_trimming_polygons_deserialized;

        ::fread(&m_support_spacing, 8, 1, file);
        ::fread(&m_support_angle, 8, 1, file);
        //FIXME
        //m_support_spacing *= 0.01 / 2;
        uint32_t n_polygons;
        ::fread(&n_polygons, 4, 1, file);
        m_support_polygons_deserialized.reserve(n_polygons);
        int32_t scale = 1;
        for (uint32_t i = 0; i < n_polygons; ++ i) {
            Polygon poly;
            uint32_t n_points;
            ::fread(&n_points, 4, 1, file);
            poly.points.reserve(n_points);
            for (uint32_t j = 0; j < n_points; ++ j) {
                coord_t x, y;
                ::fread(&x, sizeof(coord_t), 1, file);
                ::fread(&y, sizeof(coord_t), 1, file);
                poly.points.emplace_back(Point(x * scale, y * scale));
            }
            if (which == -1 || which == i)
                m_support_polygons_deserialized.emplace_back(std::move(poly));
            printf("Polygon %d, area: %lf\n", i, area(poly.points));
        }
        ::fread(&n_polygons, 4, 1, file);
        m_trimming_polygons_deserialized.reserve(n_polygons);
        for (uint32_t i = 0; i < n_polygons; ++ i) {
            Polygon poly;
            uint32_t n_points;
            ::fread(&n_points, 4, 1, file);
            poly.points.reserve(n_points);
            for (uint32_t j = 0; j < n_points; ++ j) {
                coord_t x, y;
                ::fread(&x, sizeof(coord_t), 1, file);
                ::fread(&y, sizeof(coord_t), 1, file);
                poly.points.emplace_back(Point(x * scale, y * scale));
            }
            m_trimming_polygons_deserialized.emplace_back(std::move(poly));
        }
        ::fclose(file);

        m_support_polygons_deserialized = simplify_polygons(m_support_polygons_deserialized);
        //m_support_polygons_deserialized = to_polygons(union_ex(m_support_polygons_deserialized, false));

        // Create an EdgeGrid, initialize it with projection, initialize signed distance field.
        coord_t grid_resolution = coord_t(scale_(m_support_spacing));
        BoundingBox bbox = get_extents(*m_support_polygons);
        bbox.offset(20);
        bbox.align_to_grid(grid_resolution);
        m_grid.set_bbox(bbox);
        m_grid.create(*m_support_polygons, grid_resolution);
        m_grid.calculate_sdf();
        return true;
    }

    const Polygons& support_polygons() const { return *m_support_polygons; }
    const Polygons& trimming_polygons() const { return *m_trimming_polygons; }
    const EdgeGrid::Grid& grid() const { return m_grid; }

#endif // defined(SLIC3R_DEBUG) && ! defined(SUPPORT_USE_AGG_RASTERIZER)

private:
    SupportGridPattern() {}
    SupportGridPattern& operator=(const SupportGridPattern &rhs);

#ifdef SUPPORT_USE_AGG_RASTERIZER
    // Dilate the trimming region (unmask the boundary pixels).
    static std::vector<unsigned char> dilate_trimming_region(const std::vector<unsigned char> &trimming, const Vec2i32 &grid_size)
    {
        std::vector<unsigned char> dilated(trimming.size(), 0);
        for (int r = 1; r + 1 < grid_size.y(); ++ r)
            for (int c = 1; c + 1 < grid_size.x(); ++ c) {
                //int addr = c + r * m_grid_size.x();
                // 4-neighborhood is not sufficient.
                // dilated[addr] = trimming[addr] != 0 && trimming[addr - 1] != 0 && trimming[addr + 1] != 0 && trimming[addr - m_grid_size.x()] != 0 && trimming[addr + m_grid_size.x()] != 0;
                // 8-neighborhood
                int addr = c + (r - 1) * grid_size.x();
                bool b = trimming[addr - 1] != 0 && trimming[addr] != 0 && trimming[addr + 1] != 0;
                addr += grid_size.x();
                b = b && trimming[addr - 1] != 0 && trimming[addr] != 0 && trimming[addr + 1] != 0;
                addr += grid_size.x();
                b = b && trimming[addr - 1] != 0 && trimming[addr] != 0 && trimming[addr + 1] != 0;
                dilated[addr - grid_size.x()] = b;
            }
        return dilated;
    }

    // Seed fill each of the (oversampling x oversampling) block up to the dilated trimming region.
    static void seed_fill_block(std::vector<unsigned char> &grid, Vec2i32 grid_size, const std::vector<unsigned char> &trimming,const Vec2i32 &grid_blocks, int oversampling)
    {
        int size      = oversampling;
        int stride    = grid_size.x();
        for (int block_r = 0; block_r < grid_blocks.y(); ++ block_r)
            for (int block_c = 0; block_c < grid_blocks.x(); ++ block_c) {
                // Propagate the support pixels over the macro cell up to the trimming mask.
                int                  addr      = block_c * size + 1 + (block_r * size + 1) * stride;
                unsigned char       *grid_data = grid.data() + addr;
                const unsigned char *mask_data = trimming.data() + addr;
                // Top to bottom propagation.
                #define PROPAGATION_STEP(offset) \
                    do { \
                        int addr = r * stride + c; \
                        int addr2 = addr + offset; \
                        if (grid_data[addr2] && ! mask_data[addr] && ! mask_data[addr2]) \
                            grid_data[addr] = 1; \
                    } while (0);
                for (int r = 0; r < size; ++ r) {
                    if (r > 0)
                        for (int c = 0; c < size; ++ c)
                            PROPAGATION_STEP(- stride);
                    for (int c = 1; c < size; ++ c)
                        PROPAGATION_STEP(- 1);
                    for (int c = size - 2; c >= 0; -- c)
                        PROPAGATION_STEP(+ 1);
                }
                // Bottom to top propagation.
                for (int r = size - 2; r >= 0; -- r) {
                    for (int c = 0; c < size; ++ c)
                        PROPAGATION_STEP(+ stride);
                    for (int c = 1; c < size; ++ c)
                        PROPAGATION_STEP(- 1);
                    for (int c = size - 2; c >= 0; -- c)
                        PROPAGATION_STEP(+ 1);
                }
                #undef PROPAGATION_STEP
            }
    }
#endif // SUPPORT_USE_AGG_RASTERIZER

#if 0
    // Get some internal point of an expolygon, to be used as a representative
    // sample to test, whether this island is inside another island.
    //FIXME this was quick, but not sufficiently robust.
    static Point island_sample(const ExPolygon &expoly)
    {
        // Find the lowest point lexicographically.
        const Point *pt_min = &expoly.contour.points.front();
        for (size_t i = 1; i < expoly.contour.points.size(); ++ i)
            if (expoly.contour.points[i] < *pt_min)
                pt_min = &expoly.contour.points[i];

        // Lowest corner will always be convex, in worst case denegenerate with zero angle.
        const Point &p1 = (pt_min == &expoly.contour.points.front()) ? expoly.contour.points.back() : *(pt_min - 1);
        const Point &p2 = *pt_min;
        const Point &p3 = (pt_min == &expoly.contour.points.back()) ? expoly.contour.points.front() : *(pt_min + 1);

        Vector v  = (p3 - p2) + (p1 - p2);
        double l2 = double(v(0))*double(v(0))+double(v(1))*double(v(1));
        if (l2 == 0.)
            return p2;
        double coef = 20. / sqrt(l2);
        return Point(p2(0) + coef * v(0), p2(1) + coef * v(1));
    }
#endif

    // Sample one internal point per expolygon.
    // FIXME this is quite an overkill to calculate a complete offset just to get a single point, but at least it is robust.
    static Points island_samples(const ExPolygons &expolygons)
    {
        Points pts;
        pts.reserve(expolygons.size());
        for (const ExPolygon &expoly : expolygons)
            if (expoly.contour.points.size() > 2) {
                #if 0
                    pts.push_back(island_sample(expoly));
                #else 
                    Polygons polygons = offset(expoly, - 20.f);
                    for (const Polygon &poly : polygons)
                        if (! poly.points.empty()) {
                            // Take a small fixed number of samples of this polygon for robustness.
                            int num_points  = int(poly.points.size());
                            int num_samples = std::min(num_points, 4);
                            int stride = num_points / num_samples;
                            for (int i = 0; i < num_points; i += stride)
                                pts.push_back(poly.points[i]);
                            break;
                        }
                #endif
            }
        // Sort the points lexicographically, so a binary search could be used to locate points inside a bounding box.
        std::sort(pts.begin(), pts.end());
        return pts;
    } 

    SupportMaterialStyle    m_style;
    const Polygons         *m_support_polygons;
    const Polygons         *m_trimming_polygons;
    Polygons                m_support_polygons_rotated;
    Polygons                m_trimming_polygons_rotated;
    // Angle in radians, by which the whole support is rotated.
    coordf_t                m_support_angle;
    // X spacing of the support lines parallel with the Y axis.
    coordf_t                m_support_spacing;
    coordf_t                m_extrusion_width;
    // For snug supports: Morphological closing of support areas.
    coordf_t                m_support_material_closing_radius;

#ifdef SUPPORT_USE_AGG_RASTERIZER
    Vec2i32                       m_grid_size;
    double                      m_pixel_size;
    BoundingBox                 m_bbox;
    std::vector<unsigned char>  m_grid2;
#else // SUPPORT_USE_AGG_RASTERIZER
    Slic3r::EdgeGrid::Grid      m_grid;
#endif // SUPPORT_USE_AGG_RASTERIZER

#ifdef SLIC3R_DEBUG
    // support for deserialization of m_support_polygons, m_trimming_polygons
    Polygons                m_support_polygons_deserialized;
    Polygons                m_trimming_polygons_deserialized;
#endif /* SLIC3R_DEBUG */
};

namespace SupportMaterialInternal {
    static inline bool has_bridging_perimeters(const ExtrusionLoop &loop)
    {
        for (const ExtrusionPath &ep : loop.paths)
            if (ep.role() == erOverhangPerimeter && ! ep.polyline.empty())
                return int(ep.size()) >= (ep.is_closed() ? 3 : 2);
        return false;
    }
    static bool has_bridging_perimeters(const ExtrusionEntityCollection &perimeters)
    {
        for (const ExtrusionEntity *ee : perimeters.entities) {
            if (ee->is_collection()) {
                for (const ExtrusionEntity *ee2 : static_cast<const ExtrusionEntityCollection*>(ee)->entities) {
                    assert(! ee2->is_collection());
                    if (ee2->is_loop())
                        if (has_bridging_perimeters(*static_cast<const ExtrusionLoop*>(ee2)))
                            return true;
                }
            } else if (ee->is_loop() && has_bridging_perimeters(*static_cast<const ExtrusionLoop*>(ee)))
                return true;
        }
        return false;
    }
    static bool has_bridging_fills(const ExtrusionEntityCollection &fills)
    {
        for (const ExtrusionEntity *ee : fills.entities) {
            assert(ee->is_collection());
            for (const ExtrusionEntity *ee2 : static_cast<const ExtrusionEntityCollection*>(ee)->entities) {
                assert(! ee2->is_collection());
                assert(! ee2->is_loop());
                if (ee2->role() == erBridgeInfill || ee2->role() == erInternalBridgeInfill)
                    return true;
            }
        }
        return false;
    }
    static bool has_bridging_extrusions(const Layer &layer) 
    {
        for (const LayerRegion *region : layer.regions()) {
            if (SupportMaterialInternal::has_bridging_perimeters(region->perimeters))
                return true;
            if (region->fill_surfaces.has(stBottomBridge) && has_bridging_fills(region->fills))
                return true;
        }
        return false;
    }

    static inline void collect_bridging_perimeter_areas(const ExtrusionLoop &loop, const float expansion_scaled, Polygons &out)
    {
        assert(expansion_scaled >= 0.f);
        for (const ExtrusionPath &ep : loop.paths)
            if (ep.role() == erOverhangPerimeter && ! ep.polyline.empty()) {
                float exp = 0.5f * (float)scale_(ep.width) + expansion_scaled;
                if (ep.is_closed()) {
                    if (ep.size() >= 3) {
                        // This is a complete loop.
                        // Add the outer contour first.
                        Polygon poly;
                        poly.points = ep.polyline.points;
                        poly.points.pop_back();
                        if (poly.area() < 0)
                            poly.reverse();
                        polygons_append(out, offset(poly, exp, SUPPORT_SURFACES_OFFSET_PARAMETERS));
                        Polygons holes = offset(poly, - exp, SUPPORT_SURFACES_OFFSET_PARAMETERS);
                        polygons_reverse(holes);
                        polygons_append(out, holes);
                    }
                } else if (ep.size() >= 2) {
                    // Offset the polyline.
                    polygons_append(out, offset(ep.polyline, exp, SUPPORT_SURFACES_OFFSET_PARAMETERS));
                }
            }
    }
    static void collect_bridging_perimeter_areas(const ExtrusionEntityCollection &perimeters, const float expansion_scaled, Polygons &out)
    {
        for (const ExtrusionEntity *ee : perimeters.entities) {
            if (ee->is_collection()) {
                for (const ExtrusionEntity *ee2 : static_cast<const ExtrusionEntityCollection*>(ee)->entities) {
                    assert(! ee2->is_collection());
                    if (ee2->is_loop())
                        collect_bridging_perimeter_areas(*static_cast<const ExtrusionLoop*>(ee2), expansion_scaled, out);
                }
            } else if (ee->is_loop())
                collect_bridging_perimeter_areas(*static_cast<const ExtrusionLoop*>(ee), expansion_scaled, out);
        }
    }

    static void remove_bridges_from_contacts(
        const PrintConfig   &print_config, 
        const Layer         &lower_layer,
        const Polygons      &lower_layer_polygons,
        const LayerRegion   &layerm,
        float                fw, 
        Polygons            &contact_polygons)
    {
        // compute the area of bridging perimeters
        Polygons bridges;
        {
            // Surface supporting this layer, expanded by 0.5 * nozzle_diameter, as we consider this kind of overhang to be sufficiently supported.
            Polygons lower_grown_slices = expand(lower_layer_polygons,
                //FIXME to mimic the decision in the perimeter generator, we should use half the external perimeter width.
                0.5f * float(scale_(print_config.nozzle_diameter.get_at(layerm.region().config().wall_filament-1))),
                SUPPORT_SURFACES_OFFSET_PARAMETERS);
            // Collect perimeters of this layer.
            //FIXME split_at_first_point() could split a bridge mid-way
        #if 0
            Polylines overhang_perimeters = layerm.perimeters.as_polylines();
            // workaround for Clipper bug, see Slic3r::Polygon::clip_as_polyline()
            for (Polyline &polyline : overhang_perimeters)
                polyline.points[0].x += 1;
            // Trim the perimeters of this layer by the lower layer to get the unsupported pieces of perimeters.
            overhang_perimeters = diff_pl(overhang_perimeters, lower_grown_slices);
        #else
            Polylines overhang_perimeters = diff_pl(layerm.perimeters.as_polylines(), lower_grown_slices);
        #endif
            
            // only consider straight overhangs
            // only consider overhangs having endpoints inside layer's slices
            // convert bridging polylines into polygons by inflating them with their thickness
            // since we're dealing with bridges, we can't assume width is larger than spacing,
            // so we take the largest value and also apply safety offset to be ensure no gaps
            // are left in between
            // BBS
            const PrintObjectConfig& object_config = layerm.layer()->object()->config();
            Flow perimeter_bridge_flow = layerm.bridging_flow(frPerimeter, object_config.thick_bridges);
            //FIXME one may want to use a maximum of bridging flow width and normal flow width, as the perimeters are calculated using the normal flow
            // and then turned to bridging flow, thus their centerlines are derived from non-bridging flow and expanding them by a bridging flow
            // may not expand them to the edge of their respective islands.
            const float w = float(0.5 * std::max(perimeter_bridge_flow.scaled_width(), perimeter_bridge_flow.scaled_spacing())) + scaled<float>(0.001);
            for (Polyline &polyline : overhang_perimeters)
                if (polyline.is_straight()) {
                    // This is a bridge 
                    polyline.extend_start(fw);
                    polyline.extend_end(fw);
                    // Is the straight perimeter segment supported at both sides?
                    Point pts[2]       = { polyline.first_point(), polyline.last_point() };
                    bool  supported[2] = { false, false };
                    for (size_t i = 0; i < lower_layer.lslices.size() && ! (supported[0] && supported[1]); ++ i)
                        for (int j = 0; j < 2; ++ j)
                            if (! supported[j] && lower_layer.lslices_bboxes[i].contains(pts[j]) && lower_layer.lslices[i].contains(pts[j]))
                                supported[j] = true;
                    if (supported[0] && supported[1])
                        // Offset a polyline into a thick line.
                        polygons_append(bridges, offset(polyline, w));
                }
            bridges = union_(bridges);
        }
        // remove the entire bridges and only support the unsupported edges
        //FIXME the brided regions are already collected as layerm.bridged. Use it?
        for (const Surface &surface : layerm.fill_surfaces.surfaces)
            if (surface.surface_type == stBottomBridge && surface.bridge_angle >= 0.0)
                polygons_append(bridges, surface.expolygon);
        //FIXME add the gap filled areas. Extrude the gaps with a bridge flow?
        // Remove the unsupported ends of the bridges from the bridged areas.
        //FIXME add supports at regular intervals to support long bridges!
        bridges = diff(bridges,
                // Offset unsupported edges into polygons.
                offset(layerm.unsupported_bridge_edges, scale_(SUPPORT_MATERIAL_MARGIN), SUPPORT_SURFACES_OFFSET_PARAMETERS));
        // Remove bridged areas from the supported areas.
        contact_polygons = diff(contact_polygons, bridges, ApplySafetyOffset::Yes);

        #ifdef SLIC3R_DEBUG
            static int iRun = 0;
            SVG::export_expolygons(debug_out_path("support-top-contacts-remove-bridges-run%d.svg", iRun ++),
                { { { union_ex(offset(layerm.unsupported_bridge_edges, scale_(SUPPORT_MATERIAL_MARGIN), SUPPORT_SURFACES_OFFSET_PARAMETERS)) }, { "unsupported_bridge_edges", "orange", 0.5f } },
                  { { union_ex(contact_polygons) },            { "contact_polygons",           "blue",   0.5f } },
                  { { union_ex(bridges) },                     { "bridges",                    "red",    "black", "", scaled<coord_t>(0.1f), 0.5f } } });
        #endif /* SLIC3R_DEBUG */
    }
}

std::vector<Polygons> PrintObjectSupportMaterial::buildplate_covered(const PrintObject &object) const
{
    // Build support on a build plate only? If so, then collect and union all the surfaces below the current layer.
    // Unfortunately this is an inherently serial process.
    const bool            buildplate_only = this->build_plate_only();
    std::vector<Polygons> buildplate_covered;
    if (buildplate_only) {
        BOOST_LOG_TRIVIAL(debug) << "PrintObjectSupportMaterial::buildplate_covered() - start";
        buildplate_covered.assign(object.layers().size(), Polygons());
        //FIXME prefix sum algorithm, parallelize it! Parallelization will also likely be more numerically stable.
        for (size_t layer_id = 1; layer_id < object.layers().size(); ++ layer_id) {
            const Layer &lower_layer = *object.layers()[layer_id-1];
            // Merge the new slices with the preceding slices.
            // Apply the safety offset to the newly added polygons, so they will connect
            // with the polygons collected before,
            // but don't apply the safety offset during the union operation as it would
            // inflate the polygons over and over.
            Polygons &covered = buildplate_covered[layer_id];
            covered = buildplate_covered[layer_id - 1];
            polygons_append(covered, offset(lower_layer.lslices, scale_(0.01)));
            covered = union_(covered);
        }
        BOOST_LOG_TRIVIAL(debug) << "PrintObjectSupportMaterial::buildplate_covered() - end";
    }
    return buildplate_covered;
}

struct SupportAnnotations
{
    // 🚨 s300e — `roof_expand` entra por parámetro y no se lee de `m_support_params`: esto es un
    // struct libre, no un método del generador, así que no tiene acceso a él. Es media anchura de
    // extrusión del soporte, y quien la conoce es el llamante.
    SupportAnnotations(const PrintObject &object, const std::vector<Polygons> &buildplate_covered,
                       float roof_expand) :
        enforcers_layers(object.slice_support_enforcers()),
        blockers_layers(object.slice_support_blockers()),
        buildplate_covered(buildplate_covered)
    {
        // NEOTKO_SUPPORTZONES_TAG s300e — EL ENFORCER AGARRA DONDE EL BLOQUE EMPIEZA, NO POR DONDE PASA.
        //
        // 🔑 El problema, dicho por el dueño con el pincel ya arreglado: "me ha generado techos
        // dentro del objeto pasado el muro". Y tiene toda la razón, pero la causa no es el pincel ni
        // el corredor: es el contrato del enforcer clásico, que dice "aquí dentro, soporta todo como
        // si fuera un voladizo de 90°, en TODAS las capas que el bloque cruza".
        //
        // Un pilar que sube desde la cama cruza la pieza. En cada capa donde la atraviesa hay
        // superficie de la pieza dentro del bloque que no se apoya en la de abajo —la cara interior
        // de una pared, el borde de una cavidad— y el enforcer siembra su contacto ahí. Eso es el
        // techo dentro del muro.
        //
        // 🔑 La distinción que faltaba es geométrica y no necesita heurísticas: el contacto legítimo
        // está donde el bloque EMPIEZA, o sea en su techo, que es lo que se apoyó contra la
        // superficie que el usuario eligió. Por donde el bloque sólo PASA no hay nada que agarrar.
        //
        // Y "donde empieza" se calcula capa a capa con un diff: lo que hay del bloque en esta capa y
        // no había en la de arriba. En el tramo que atraviesa la pared el bloque ya estaba arriba,
        // así que ahí no queda nada y no se siembra. Exacto, barato, y sin mirar la pieza.
        {
            const std::vector<SupportZoneSlices> zones = object.slice_support_enforcers_per_zone();
            for (const SupportZoneSlices &z : zones) {
                // 🚨 `ModelConfig` no tiene `opt_bool()` (sí `opt_int`/`opt_float`), así que la
                // opción se lee por su tipo. Con `opt_int` compilaría y devolvería basura.
                if (z.model_volume == nullptr)
                    continue;
                const auto *ro = dynamic_cast<const ConfigOptionBool *>(
                    z.model_volume->config.option("neotko_zone_roof_only"));
                if (ro == nullptr || ! ro->value)
                    continue;
                roof_only_layers.resize(std::max(roof_only_layers.size(), z.slices.size()), Polygons());
                for (size_t i = 0; i < z.slices.size(); ++ i) {
                    if (z.slices[i].empty())
                        continue;
                    // NEOTKO_SUPPORTZONES_TAG s300g — el techo lo dice `roof_layer`, calculado al
                    // rebanar (`PrintObjectSlice.cpp`) compensando la inclinación del bloque.
                    //
                    // 🚨 Aquí había un `diff(slices[i], slices[i+1])` a secas, y por eso este bloque
                    // sembraba en 31 capas seguidas: en un bloque inclinado ese diff NUNCA sale
                    // vacío. El comentario de más abajo ("si sale una línea por capa, ESO es el
                    // hallazgo") estaba describiendo este fallo sin que nadie lo leyera como tal.
                    if (i >= z.roof_layer.size() || z.roof_layer[i] == 0)
                        continue;
                    // La banda de techo en esta capa. La de más arriba no tiene nada encima, así
                    // que es techo entera.
                    Polygons top = (i + 1 < z.slices.size() && ! z.slices[i + 1].empty())
                        ? diff(z.slices[i], z.slices[i + 1])
                        : z.slices[i];
                    if (top.empty())
                        continue;
                    // ⚠️ Se ensancha media anchura de extrusión. Un techo de bloque perfectamente
                    // vertical daría una banda de área cero al restar la capa de arriba, y el
                    // contacto se quedaría en nada justo donde más falta hace. Con el ensanche, un
                    // techo inclinado siembra su franja y uno vertical no siembra: que es lo
                    // correcto, porque un lado vertical no sujeta nada.
                    top = expand(top, roof_expand, SUPPORT_SURFACES_OFFSET_PARAMETERS);
                    polygons_append(roof_only_layers[i], std::move(top));
                }
            }
            // 🚨 Y se RESTAN del montón clásico, porque `slice_support_enforcers()` las metió ahí
            // como a cualquier otro enforcer. Sin esta resta la zona haría las dos cosas a la vez y
            // el modo nuevo no cambiaría nada, que es la forma más silenciosa de que una opción
            // parezca no funcionar.
            //
            // ⚠️ Se resta la SLICE ENTERA de la zona, no sólo su techo: lo que se quiere es que esta
            // zona deje de sembrar por el camino clásico en toda su altura.
            for (const SupportZoneSlices &z : zones) {
                if (z.model_volume == nullptr)
                    continue;
                const auto *ro = dynamic_cast<const ConfigOptionBool *>(
                    z.model_volume->config.option("neotko_zone_roof_only"));
                if (ro == nullptr || ! ro->value)
                    continue;
                for (size_t i = 0; i < enforcers_layers.size() && i < z.slices.size(); ++ i)
                    if (! enforcers_layers[i].empty() && ! z.slices[i].empty())
                        enforcers_layers[i] = diff(enforcers_layers[i], z.slices[i]);
            }
        }

        // Append custom supports.
        object.project_and_append_custom_facets(false, EnforcerBlockerType::ENFORCER, enforcers_layers);
        object.project_and_append_custom_facets(false, EnforcerBlockerType::BLOCKER, blockers_layers);

        // Expand the blocker a bit. Custom blockers produce strips
        // spanning just the projection between the two slices.
        // Subtracting them as they are may leave unwanted narrow
        // residues of diff_polygons that would then be supported.
        for (auto& blocker : blockers_layers) {
            if (!blocker.empty())
                blocker = expand(union_(blocker), float(1000. * SCALED_EPSILON));
        }
    }

    std::vector<Polygons>         enforcers_layers;
    // NEOTKO_SUPPORTZONES_TAG s299c — las zonas que sólo siembran bajo superficie sin apoyo.
    std::vector<Polygons>         roof_only_layers;
    std::vector<Polygons>         blockers_layers;
    const std::vector<Polygons>&  buildplate_covered;
};

struct SlicesMarginCache
{
    float       offset { -1 };
    // Trimming polygons, including possibly the "build plate only" mask.
    Polygons    polygons;
    // Trimming polygons, without the "build plate only" mask. If empty, use polygons.
    Polygons    all_polygons;
};

// BBS
static const double length_thresh_well_supported = scale_(6);  // min: 6mm
static const double area_thresh_well_supported = SQ(length_thresh_well_supported);  // min: 6x6=36mm^2
static const double sharp_tail_xy_gap = 0.2f;
static const double no_overlap_xy_gap = 0.2f;
static const double sharp_tail_max_support_height = 16.f;

// Tuple: overhang_polygons, contact_polygons, enforcer_polygons, no_interface_offset
// no_interface_offset: minimum of external perimeter widths
static inline ExPolygons detect_overhangs(
    const Layer             &layer,
    const size_t             layer_id,
    Polygons                &lower_layer_polygons,
    const PrintConfig       &print_config, 
    const PrintObjectConfig &object_config,
    SupportAnnotations      &annotations, 
    const double             gap_xy
#ifdef SLIC3R_DEBUG
    , size_t                 iRun
#endif // SLIC3R_DEBUG
    )
{
    // Snug overhang polygons.
    Polygons overhang_polygons;

    // BBS.
    const bool   auto_normal_support = object_config.support_type.value == stNormalAuto;
    const bool   buildplate_only = ! annotations.buildplate_covered.empty();
    // If user specified a custom angle threshold, convert it to radians.
    // Zero means automatic overhang detection.
    // +1 makes the threshold inclusive
    double thresh_angle = object_config.support_threshold_angle.value > 0 ? object_config.support_threshold_angle.value + 1 : 0;
    thresh_angle = std::min(thresh_angle, 89.); // BBS should be smaller than 90
    const double threshold_rad = Geometry::deg2rad(thresh_angle);
    const coordf_t max_bridge_length = scale_(object_config.max_bridge_length.value);
    const bool bridge_no_support = object_config.bridge_no_support.value;
    const coordf_t xy_expansion = scale_(object_config.support_expansion.value);
    float lower_layer_offset = 0;

    if (layer_id == 0)
    {
        // Don't fill in the holes. The user may apply a higher raft_expansion if one wants a better 1st layer adhesion.
        overhang_polygons = to_polygons(layer.lslices);

        for (auto& slice : layer.lslices) {
            auto bbox_size = get_extents(slice).size();
            if (g_config_support_sharp_tails &&
                !(bbox_size.x() > length_thresh_well_supported && bbox_size.y() > length_thresh_well_supported))
            {
                layer.sharp_tails.push_back(slice);
                layer.sharp_tails_height.push_back(layer.height);
            }
        }
    }
    else if (! layer.regions().empty())
    {
        // Generate overhang / contact_polygons for non-raft layers.
        const Layer &lower_layer  = *layer.lower_layer;
        const bool   has_enforcer = !annotations.enforcers_layers.empty() && !annotations.enforcers_layers[layer_id].empty();
        // Can't directly use lower_layer.lslices, or we'll miss some very sharp tails.
        // Filter out areas whose diameter that is smaller than extrusion_width. Do not use offset2() for this purpose!
        // FIXME if there are multiple regions with different extrusion width, the following code may not be right.
        float fw = float(layer.regions().front()->flow(frExternalPerimeter).scaled_width());
        ExPolygons lower_layer_expolys;
        for (const ExPolygon& expoly : lower_layer.lslices) {
            if (!offset_ex(expoly, -fw / 2).empty()) {
                lower_layer_expolys.emplace_back(expoly);
            }
        }

        for (LayerRegion *layerm : layer.regions()) {
            // Extrusion width accounts for the roundings of the extrudates.
            // It is the maximum widh of the extrudate.
            float fw = float(layerm->flow(frExternalPerimeter).scaled_width());
            lower_layer_offset  = 
                (layer_id < (size_t)object_config.enforce_support_layers.value) ? 
                    // Enforce a full possible support, ignore the overhang angle.
                    0.f :
                (threshold_rad > 0. ? 
                    // Overhang defined by an angle.
                    float(scale_(lower_layer.height / tan(threshold_rad))) :
                    // Overhang defined by overlap.
                    fw - float(scale_(object_config.support_threshold_overlap.get_abs_value(unscale_(fw)))));
            // Overhang polygons for this layer and region.
            Polygons diff_polygons;
            Polygons layerm_polygons = to_polygons(layerm->slices.surfaces);
            if (lower_layer_offset == 0.f) {
                // Support everything.
                diff_polygons = diff(layerm_polygons, lower_layer_polygons);
                if (buildplate_only) {
                    // Don't support overhangs above the top surfaces.
                    // This step is done before the contact surface is calculated by growing the overhang region.
                    diff_polygons = diff(diff_polygons, annotations.buildplate_covered[layer_id]);
                }
            } else if (auto_normal_support) {
                // Get the regions needing a suport, collapse very tiny spots.
                //FIXME cache the lower layer offset if this layer has multiple regions.
                diff_polygons = 
                    diff(layerm_polygons,
                            expand(lower_layer_polygons, lower_layer_offset, SUPPORT_SURFACES_OFFSET_PARAMETERS));
                if (buildplate_only && ! annotations.buildplate_covered[layer_id].empty()) {
                    // Don't support overhangs above the top surfaces.
                    // This step is done before the contact surface is calculated by growing the overhang region.
                    diff_polygons = diff(diff_polygons, annotations.buildplate_covered[layer_id]);
                }
                if (! diff_polygons.empty()) {
                    // Offset the support regions back to a full overhang, restrict them to the full overhang.
                    // This is done to increase size of the supporting columns below, as they are calculated by 
                    // propagating these contact surfaces downwards.
                    diff_polygons = diff(intersection(expand(diff_polygons, lower_layer_offset, SUPPORT_SURFACES_OFFSET_PARAMETERS), layerm_polygons), lower_layer_polygons);
                }
                //FIXME add user defined filtering here based on minimal area or minimum radius or whatever.

                // BBS
                if (g_config_support_sharp_tails) {
                    for (ExPolygon& expoly : layerm->raw_slices) {
                        if (offset_ex(expoly, -0.5 * fw).empty()) continue;
                        bool is_sharp_tail = false;
                        float accum_height = layer.height;

                        // 1. nothing below
                        // Check whether this is a sharp tail region.
                        // Should use lower_layer_expolys without any offset. Otherwise, it may missing sharp tails near the main body.
                        if (!overlaps(offset_ex(expoly, 0.5 * fw), lower_layer_expolys)) {
                            is_sharp_tail = expoly.area() < area_thresh_well_supported && !offset_ex(expoly, -0.1 * fw).empty();
                        }

                        if (is_sharp_tail) {
                            ExPolygons overhang = diff_ex({ expoly }, lower_layer_expolys);
                            layer.sharp_tails.push_back(expoly);
                            layer.sharp_tails_height.push_back(accum_height);
                            overhang = offset_ex(overhang, 0.05 * fw);
                            polygons_append(diff_polygons, to_polygons(overhang));
                        }
                    }
                }
            }

            if (diff_polygons.empty())
                continue;

            // Apply the "support blockers".
            if (!annotations.blockers_layers.empty() && !annotations.blockers_layers[layer_id].empty()) {
                const auto& blocker = annotations.blockers_layers[layer_id];
                diff_polygons = diff(diff_polygons, blocker);
                layer.sharp_tails = diff_ex(layer.sharp_tails, blocker);
            }

            if (bridge_no_support) {
                //FIXME Expensive, potentially not precise enough. Misses gap fill extrusions, which bridge.
                SupportMaterialInternal::remove_bridges_from_contacts(
                    print_config, lower_layer, lower_layer_polygons, *layerm, fw, diff_polygons);
            }

            if (diff_polygons.empty() || offset(diff_polygons, -0.1 * fw).empty())
                continue;

            if (xy_expansion != 0) { diff_polygons = expand(diff_polygons, xy_expansion, SUPPORT_SURFACES_OFFSET_PARAMETERS); }

            polygons_append(overhang_polygons, diff_polygons);
        } // for each layer.region
    }

    ExPolygons overhang_areas = union_ex(overhang_polygons);
    // check cantilever
    if (layer.lower_layer) {
        for (ExPolygon& poly : overhang_areas) {
            float fw = float(layer.regions().front()->flow(frExternalPerimeter).scaled_width());
            auto cluster_boundary_ex = intersection_ex(poly, offset_ex(layer.lower_layer->lslices, std::max(fw, lower_layer_offset) + scale_(0.1)));
            Polygons cluster_boundary = to_polygons(cluster_boundary_ex);
            if (cluster_boundary.empty()) continue;
            double dist_max = 0;
            for (auto& pt : poly.contour.points) {
                double dist_pt = std::numeric_limits<double>::max();
                for (auto& ply : cluster_boundary) {
                    double d = ply.distance_to(pt);
                    dist_pt = std::min(dist_pt, d);
                }
                dist_max = std::max(dist_max, dist_pt);
            }
            if (dist_max > scale_(3)) {  // is cantilever if the farmost point is larger than 3mm away from base                            
                layer.cantilevers.emplace_back(poly);
            }
        }
    }

    return overhang_areas;
}

// Tuple: overhang_polygons, contact_polygons, enforcer_polygons, no_interface_offset
// no_interface_offset: minimum of external perimeter widths
static inline std::tuple<Polygons, Polygons, double> detect_contacts(
    const Layer& layer,
    const size_t             layer_id,
    Polygons& overhang_polygons,
    Polygons& lower_layer_polygons,
    const PrintConfig& print_config,
    const PrintObjectConfig& object_config,
    SupportAnnotations& annotations,
    SlicesMarginCache& slices_margin,
    const double             gap_xy
#ifdef SLIC3R_DEBUG
    , size_t                 iRun
#endif // SLIC3R_DEBUG
)
{
    // Expanded for stability, trimmed by gap_xy.
    Polygons contact_polygons;
    // Enforcers projected to overhangs, trimmed
    Polygons enforcer_polygons;

    // BBS.
    const bool   auto_normal_support = object_config.support_type.value == stNormalAuto;
    const bool   buildplate_only = !annotations.buildplate_covered.empty();
    float        no_interface_offset = 0.f;

    if (layer_id == 0)
    {
        // Expand for better stability.
        contact_polygons = object_config.raft_expansion.value > 0 ? expand(overhang_polygons, scaled<float>(object_config.raft_expansion.value)) : overhang_polygons;
    }
    else if (!layer.regions().empty())
    {
        // Generate overhang / contact_polygons for non-raft layers.
        const Layer& lower_layer = *layer.lower_layer;
        const bool   has_enforcer = !annotations.enforcers_layers.empty() && !annotations.enforcers_layers[layer_id].empty();
        const ExPolygons& lower_layer_expolys = lower_layer.lslices;
        const ExPolygons& lower_layer_sharptails = lower_layer.sharp_tails;

        // Cache support trimming polygons derived from lower layer polygons, possible merged with "on build plate only" trimming polygons.
        auto slices_margin_update =
            [&slices_margin, &layer, &lower_layer, &lower_layer_polygons, buildplate_only, has_enforcer, &annotations, layer_id]
        (float slices_margin_offset, float no_interface_offset) {
            if (slices_margin.offset != slices_margin_offset) {
                slices_margin.offset = slices_margin_offset;
                slices_margin.polygons = (slices_margin_offset == 0.f) ?
                    lower_layer_polygons :
                    // What is the purpose of no_interface_offset? Likely to not trim the contact layer by lower layer regions that are too thin to extrude?
                    offset2(lower_layer.lslices, -no_interface_offset * 0.5f, slices_margin_offset + no_interface_offset * 0.5f, SUPPORT_SURFACES_OFFSET_PARAMETERS);
                if (buildplate_only && !annotations.buildplate_covered[layer_id].empty()) {
                    if (has_enforcer)
                        // Make a backup of trimming polygons before enforcing "on build plate only".
                        slices_margin.all_polygons = slices_margin.polygons;
                    // Trim the inflated contact surfaces by the top surfaces as well.
                    slices_margin.polygons = union_(slices_margin.polygons, annotations.buildplate_covered[layer_id]);
                }
            }
        };

        no_interface_offset = std::accumulate(layer.regions().begin(), layer.regions().end(), FLT_MAX,
            [](float acc, const LayerRegion* layerm) { return std::min(acc, float(layerm->flow(frExternalPerimeter).scaled_width())); });

        float lower_layer_offset = 0;
        for (LayerRegion* layerm : layer.regions()) {
            Polygons layerm_polygons = to_polygons(layerm->slices.surfaces);

            // Overhang polygons for this layer and region.
            Polygons diff_polygons = intersection(overhang_polygons, layerm_polygons);
            if (diff_polygons.empty())
                continue;

            // Let's define the required contact area by using a max gap of half the upper 
            // extrusion width and extending the area according to the configured margin.
            // We increment the area in steps because we don't want our support to overflow
            // on the other side of the object (if it's very thin).
            {
                //FIMXE 1) Make the offset configurable, 2) Make the Z span configurable.
                //FIXME one should trim with the layer span colliding with the support layer, this layer
                // may be lower than lower_layer, so the support area needed may need to be actually bigger!
                // For the same reason, the non-bridging support area may be smaller than the bridging support area!
                slices_margin_update(std::min(lower_layer_offset, float(scale_(gap_xy))), no_interface_offset);
                // Offset the contact polygons outside.
#if 0
                for (size_t i = 0; i < NUM_MARGIN_STEPS; ++ i) {
                    diff_polygons = diff(
                        offset(
                            diff_polygons,
                            scaled<float>(SUPPORT_MATERIAL_MARGIN / NUM_MARGIN_STEPS),
                            ClipperLib::jtRound,
                            // round mitter limit
                            scale_(0.05)),
                        slices_margin.polygons);
                }
#else
                diff_polygons = diff(diff_polygons, slices_margin.polygons);
#endif
            }
            polygons_append(contact_polygons, diff_polygons);
        } // for each layer.region

        if (has_enforcer)
            if (const Polygons& enforcer_polygons_src = annotations.enforcers_layers[layer_id]; !enforcer_polygons_src.empty()) {
                // Enforce supports (as if with 90 degrees of slope) for the regions covered by the enforcer meshes.
#ifdef SLIC3R_DEBUG
                ExPolygons enforcers_united = union_ex(enforcer_polygons_src);
#endif // SLIC3R_DEBUG
                enforcer_polygons = diff(intersection(layer.lslices, enforcer_polygons_src),
                    // Inflate just a tiny bit to avoid intersection of the overhang areas with the object.
                    expand(lower_layer_polygons, 0.05f * no_interface_offset, SUPPORT_SURFACES_OFFSET_PARAMETERS));
#ifdef SLIC3R_DEBUG
                SVG::export_expolygons(debug_out_path("support-top-contacts-enforcers-run%d-layer%d-z%f.svg", iRun, layer_id, layer.print_z),
                    { { layer.lslices,                                 { "layer.lslices",              "gray",   0.2f } },
                      { { union_ex(lower_layer_polygons) },            { "lower_layer_polygons",       "green",  0.5f } },
                      { enforcers_united,                              { "enforcers",                  "blue",   0.5f } },
                      { { union_safety_offset_ex(enforcer_polygons) }, { "new_contacts",               "red",    "black", "", scaled<coord_t>(0.1f), 0.5f } } });
#endif /* SLIC3R_DEBUG */
                if (!enforcer_polygons.empty()) {
                    polygons_append(overhang_polygons, enforcer_polygons);
                    slices_margin_update(std::min(lower_layer_offset, float(scale_(gap_xy))), no_interface_offset);
                    polygons_append(contact_polygons, diff(enforcer_polygons, slices_margin.all_polygons.empty() ? slices_margin.polygons : slices_margin.all_polygons));
                }
            }

        // NEOTKO_SUPPORTZONES_TAG s300e — LA ZONA SIEMBRA EN EL TECHO DE SU BLOQUE.
        //
        // Lo que llega en `roof_only_layers` ya NO es la sección del bloque: es sólo su techo en esta
        // capa (lo que aparece aquí y no estaba en la de arriba), calculado en `SupportAnnotations`.
        // Así que aquí se hace lo MISMO que con un enforcer normal — cruzar con la pieza y quitar lo
        // que se apoya — pero sobre una franja que, por construcción, sólo existe donde el bloque
        // termina por arriba.
        //
        // 🚨 Ahí está la diferencia con la versión anterior, que miraba "superficie sin apoyo" en
        // toda la sección del bloque: dentro de una pieza hueca la cara interior de la pared TAMBIÉN
        // es superficie sin apoyo, así que aquel criterio seguía sembrando techos pasado el muro.
        // Éste no puede: por donde el bloque sólo pasa, no hay techo.
        if (! annotations.roof_only_layers.empty() && layer_id < annotations.roof_only_layers.size()
            && ! annotations.roof_only_layers[layer_id].empty()) {
            Polygons roof = diff(intersection(layer.lslices, annotations.roof_only_layers[layer_id]),
                                 expand(lower_layer_polygons, 0.05f * no_interface_offset,
                                        SUPPORT_SURFACES_OFFSET_PARAMETERS));
            if (! roof.empty() && ! annotations.blockers_layers.empty()
                && ! annotations.blockers_layers[layer_id].empty())
                roof = diff(roof, annotations.blockers_layers[layer_id]);
            if (! roof.empty()) {
                polygons_append(enforcer_polygons, roof);
                polygons_append(overhang_polygons, roof);
                slices_margin_update(std::min(lower_layer_offset, float(scale_(gap_xy))), no_interface_offset);
                const Polygons contact_here = diff(roof, slices_margin.all_polygons.empty() ? slices_margin.polygons : slices_margin.all_polygons);
                // 🔎 Sólo escribe cuando esta capa siembra algo. Con el techo del bloque bien
                // calculado son unas pocas capas por zona; si sale una línea por capa, ESO es el
                // hallazgo — quiere decir que el bloque termina por arriba en todas, o sea que algo
                // no cuadra con su geometría.
                CORRIDOR_LOG("[CORRIDOR] s300e techo layer=" << layer_id << " z=" << layer.print_z
                    << " techo_bloque=" << unscale<double>(unscale<double>(area(roof))) << "mm2"
                    << " contacto=" << unscale<double>(unscale<double>(area(contact_here))) << "mm2");
                polygons_append(contact_polygons, contact_here);
            }
        }
    }

    return std::make_tuple(std::move(contact_polygons), std::move(enforcer_polygons), no_interface_offset);
}

// find the object layer that is closest to the {layer.bottom_z-gap_support_object} for top contact,
// or {layer.print_z+gap_object_support} for bottom contact
Layer* sync_gap_with_object_layer(const Layer& layer, const coordf_t gap_support_object, bool is_top_contact)
{
    // sync gap with the object layer height
    float gap_synced = 0;
    if (is_top_contact) {
        Layer* lower_layer = layer.lower_layer, * last_valid_gap_layer = layer.lower_layer;
        while (lower_layer && gap_synced < gap_support_object) {
            last_valid_gap_layer = lower_layer;
            gap_synced += lower_layer->height;
            lower_layer = lower_layer->lower_layer;

        }
        // maybe gap_synced is too large, find the nearest object layer (one layer above may be better)
        if (std::abs(gap_synced - last_valid_gap_layer->height - gap_support_object) < std::abs(gap_synced - gap_support_object)) {
            gap_synced -= last_valid_gap_layer->height;
            last_valid_gap_layer = last_valid_gap_layer->upper_layer;
        }
        lower_layer = last_valid_gap_layer;  // layer just below the last valid gap layer
        if (last_valid_gap_layer->lower_layer)
            lower_layer = last_valid_gap_layer->lower_layer;
        return lower_layer;
    }else{
        Layer* upper_layer = layer.upper_layer, * last_valid_gap_layer = layer.upper_layer;
        while (upper_layer && gap_synced < gap_support_object) {
            last_valid_gap_layer = upper_layer;
            gap_synced += upper_layer->height;
            upper_layer = upper_layer->upper_layer;
        }
        // maybe gap_synced is too large, find the nearest object layer (one layer above may be better)
        if (std::abs(gap_synced - last_valid_gap_layer->height - gap_support_object) < std::abs(gap_synced - gap_support_object)) {
            gap_synced -= last_valid_gap_layer->height;
            last_valid_gap_layer = last_valid_gap_layer->lower_layer;
        }
        if (gap_support_object > 0) {
            upper_layer = last_valid_gap_layer;  // layer just above the last valid gap layer
            if (last_valid_gap_layer->upper_layer)
                upper_layer = last_valid_gap_layer->upper_layer;
        }
        return upper_layer;
    }
}

// Allocate one, possibly two support contact layers.
// For "thick" overhangs, one support layer will be generated to support normal extrusions, the other to support the "thick" extrusions.
static inline std::pair<SupportGeneratorLayer*, SupportGeneratorLayer*> new_contact_layer(
    const PrintConfig                                   &print_config, 
    const PrintObjectConfig                             &object_config,
    const SlicingParameters                             &slicing_params,
    const coordf_t                                       support_layer_height_min,
    const Layer                                         &layer, 
    SupportGeneratorLayerStorage                        &layer_storage)
{
    double print_z, bottom_z, height;
    SupportGeneratorLayer* bridging_layer = nullptr;
    assert(layer.id() >= slicing_params.raft_layers());
    size_t layer_id = layer.id() - slicing_params.raft_layers();

    if (layer_id == 0) {
        // This is a raft contact layer sitting directly on the print bed.
        assert(slicing_params.has_raft());
        print_z  = slicing_params.raft_contact_top_z;
        bottom_z = slicing_params.raft_interface_top_z;
        height   = slicing_params.contact_raft_layer_height;
    } else if (slicing_params.soluble_interface) {
        // Align the contact surface height with a layer immediately below the supported layer.
        // Interface layer will be synchronized with the object.
        print_z  = layer.bottom_z();
        height   = layer.lower_layer->height;
        bottom_z = (layer_id == 1) ? slicing_params.object_print_z_min : layer.lower_layer->lower_layer->print_z;
    }
    else {
        // BBS: need to consider adaptive layer heights
        if (print_config.independent_support_layer_height) {
            print_z = layer.bottom_z() - slicing_params.gap_support_object;
            height = 0;
        }
        else {
            Layer* synced_layer = sync_gap_with_object_layer(layer, slicing_params.gap_support_object, true);
            print_z = synced_layer->print_z;
            height = synced_layer->height;
        }
        bottom_z = print_z - height;
        // Ignore this contact area if it's too low.
        // Don't want to print a layer below the first layer height as it may not stick well.
        //FIXME there may be a need for a single layer support, then one may decide to print it either as a bottom contact or a top contact
        // and it may actually make sense to do it with a thinner layer than the first layer height.
        if (print_z < slicing_params.first_print_layer_height - EPSILON) {
            // This contact layer is below the first layer height, therefore not printable. Don't support this surface.
            return std::pair<SupportGeneratorLayer*, SupportGeneratorLayer*>(nullptr, nullptr);
        }
        const bool     has_raft    = slicing_params.raft_layers() > 1;
        const coordf_t min_print_z = has_raft ? slicing_params.raft_contact_top_z : slicing_params.first_print_layer_height;
        if (print_z < min_print_z + support_layer_height_min) {
            // Align the layer with the 1st layer height or the raft contact layer.
            // With raft active, any contact layer below the raft_contact_top_z will be brought to raft_contact_top_z to extend the raft area.
            print_z  = min_print_z;
            bottom_z = has_raft ? slicing_params.raft_interface_top_z : 0;
            height   = has_raft ? slicing_params.contact_raft_layer_height : min_print_z;
        } else {
            // Don't know the height of the top contact layer yet. The top contact layer is printed with a normal flow and 
            // its height will be set adaptively later on.
        }

        // Contact layer will be printed with a normal flow, but
        // it will support layers printed with a bridging flow.
        if (object_config.thick_bridges && SupportMaterialInternal::has_bridging_extrusions(layer) && print_config.independent_support_layer_height) {
            coordf_t bridging_height = 0.;
            for (const LayerRegion* region : layer.regions())
                bridging_height += region->region().bridging_height_avg(print_config);
            bridging_height /= coordf_t(layer.regions().size());
            // BBS: align bridging height
            if (!print_config.independent_support_layer_height)
                bridging_height = std::ceil(bridging_height / object_config.layer_height - EPSILON) * object_config.layer_height;
            coordf_t bridging_print_z = layer.print_z - bridging_height - slicing_params.gap_support_object;
            if (bridging_print_z >= min_print_z) {
                // Not below the first layer height means this layer is printable.
                if (print_z < min_print_z + support_layer_height_min) {
                    // Align the layer with the 1st layer height or the raft contact layer.
                    bridging_print_z = min_print_z;
                }
                if (bridging_print_z < print_z - EPSILON) {
                    // Allocate the new layer.
                    bridging_layer = &layer_storage.allocate(SupporLayerType::TopContact);
                    bridging_layer->idx_object_layer_above = layer_id;
                    bridging_layer->print_z = bridging_print_z;
                    if (bridging_print_z == slicing_params.first_print_layer_height) {
                        bridging_layer->bottom_z = 0;
                        bridging_layer->height = slicing_params.first_print_layer_height;
                    } else {
                        // BBS: if independent_support_layer_height is not enabled, the support layer_height should be the same as layer height.
                        // Note that for this case, adaptive layer height must be disabled.
                        bridging_layer->height = print_config.independent_support_layer_height ? 0. : object_config.layer_height;
                        // Don't know the height yet.
                        bridging_layer->bottom_z = bridging_print_z - bridging_layer->height;
                    }
                }
            }
        }
    }

    SupportGeneratorLayer &new_layer = layer_storage.allocate(SupporLayerType::TopContact);
    new_layer.idx_object_layer_above = layer_id;
    new_layer.print_z  = print_z;
    new_layer.bottom_z = bottom_z;
    new_layer.height   = height;
    return std::make_pair(&new_layer, bridging_layer);
}

static inline void fill_contact_layer(
    SupportGeneratorLayer &new_layer,
    size_t                   layer_id,
    const SlicingParameters &slicing_params,
    const PrintObjectConfig &object_config,
    const SlicesMarginCache &slices_margin, 
    const Polygons          &overhang_polygons, 
    const Polygons          &contact_polygons, 
    const Polygons          &enforcer_polygons, 
    const Polygons          &lower_layer_polygons,
    const Flow              &support_material_flow,
    float                    no_interface_offset
#ifdef SLIC3R_DEBUG
    , size_t                 iRun,
    const Layer             &layer
#endif // SLIC3R_DEBUG
    )
{
    const SupportGridParams grid_params(object_config, support_material_flow);

    Polygons lower_layer_polygons_for_dense_interface_cache;
    auto lower_layer_polygons_for_dense_interface = [&lower_layer_polygons_for_dense_interface_cache, &lower_layer_polygons, no_interface_offset]() -> const Polygons& {
        if (lower_layer_polygons_for_dense_interface_cache.empty())
            lower_layer_polygons_for_dense_interface_cache = 
                //FIXME no_interface_offset * 0.6f offset is not quite correct, one shall derive it based on an angle thus depending on layer height.
            opening(lower_layer_polygons, no_interface_offset * 0.5f, no_interface_offset * (0.6f + 0.5f), SUPPORT_SURFACES_OFFSET_PARAMETERS);
        return lower_layer_polygons_for_dense_interface_cache;
    };

    // Stretch support islands into a grid, trim them. 
    SupportGridPattern support_grid_pattern(&contact_polygons, &slices_margin.polygons, grid_params);
    // 1) Contact polygons will be projected down. To keep the interface and base layers from growing, return a contour a tiny bit smaller than the grid cells.
    new_layer.contact_polygons = std::make_unique<Polygons>(support_grid_pattern.extract_support(grid_params.expansion_to_propagate, true
#ifdef SLIC3R_DEBUG
        , "top_contact_polygons", iRun, layer_id, layer.print_z
#endif // SLIC3R_DEBUG
        ));
    // 2) infill polygons, expand them by half the extrusion width + a tiny bit of extra.
    bool reduce_interfaces = object_config.support_style.value != smsSnug && layer_id > 0 && !slicing_params.soluble_interface;
    if (reduce_interfaces) {
        // Reduce the amount of dense interfaces: Do not generate dense interfaces below overhangs with 60% overhang of the extrusions.
        Polygons dense_interface_polygons = diff(overhang_polygons, lower_layer_polygons_for_dense_interface());
        if (! dense_interface_polygons.empty()) {
            dense_interface_polygons =
                diff(
                    // Regularize the contour.
                    expand(dense_interface_polygons, no_interface_offset * 0.1f),
                    slices_margin.polygons);
            // Support islands, to be stretched into a grid.
            //FIXME The regularization of dense_interface_polygons above may stretch dense_interface_polygons outside of the contact polygons,
            // thus some dense interface areas may not get supported. Trim the excess with contact_polygons at the following line.
            // See for example GH #4874.
            Polygons dense_interface_polygons_trimmed = intersection(dense_interface_polygons, *new_layer.contact_polygons);
            // Stretch support islands into a grid, trim them. 
            SupportGridPattern support_grid_pattern(&dense_interface_polygons_trimmed, &slices_margin.polygons, grid_params);
            new_layer.polygons = support_grid_pattern.extract_support(grid_params.expansion_to_slice, false
#ifdef SLIC3R_DEBUG
                , "top_contact_polygons2", iRun, layer_id, layer.print_z
#endif // SLIC3R_DEBUG
                );
    #ifdef SLIC3R_DEBUG
            SVG::export_expolygons(debug_out_path("support-top-contacts-final1-run%d-layer%d-z%f.svg", iRun, layer_id, layer.print_z),
                { { { union_ex(lower_layer_polygons) },               { "lower_layer_polygons",       "gray",   0.2f } },
                    { { union_ex(*new_layer.contact_polygons) },      { "new_layer.contact_polygons", "yellow", 0.5f } },
                    { { union_ex(slices_margin.polygons) },           { "slices_margin_cached",       "blue",   0.5f } },
                    { { union_ex(dense_interface_polygons) },         { "dense_interface_polygons",   "green",  0.5f } },
                    { { union_safety_offset_ex(new_layer.polygons) }, { "new_layer.polygons",         "red",    "black", "", scaled<coord_t>(0.1f), 0.5f } } });
            //support_grid_pattern.serialize(debug_out_path("support-top-contacts-final-run%d-layer%d-z%f.bin", iRun, layer_id, layer.print_z));
            SVG::export_expolygons(debug_out_path("support-top-contacts-final2-run%d-layer%d-z%f.svg", iRun, layer_id, layer.print_z),
                { { { union_ex(lower_layer_polygons) },               { "lower_layer_polygons",       "gray",   0.2f } },
                    { { union_ex(*new_layer.contact_polygons) },      { "new_layer.contact_polygons", "yellow", 0.5f } },
                    { { union_ex(contact_polygons) },                 { "contact_polygons",           "blue",   0.5f } },
                    { { union_ex(dense_interface_polygons) },         { "dense_interface_polygons",   "green",  0.5f } },
                    { { union_safety_offset_ex(new_layer.polygons) }, { "new_layer.polygons",         "red",    "black", "", scaled<coord_t>(0.1f), 0.5f } } });
    #endif /* SLIC3R_DEBUG */
        }
    } else {
        new_layer.polygons = support_grid_pattern.extract_support(grid_params.expansion_to_slice, true
#ifdef SLIC3R_DEBUG
            , "top_contact_polygons3", iRun, layer_id, layer.print_z
#endif // SLIC3R_DEBUG
            );
    }

    if (! enforcer_polygons.empty() && ! slices_margin.all_polygons.empty() && layer_id > 0) {
        // Support enforcers used together with support enforcers. The support enforcers need to be handled separately from the rest of the support.
        
        SupportGridPattern support_grid_pattern(&enforcer_polygons, &slices_margin.all_polygons, grid_params);
        // 1) Contact polygons will be projected down. To keep the interface and base layers from growing, return a contour a tiny bit smaller than the grid cells.
        new_layer.enforcer_polygons = std::make_unique<Polygons>(support_grid_pattern.extract_support(grid_params.expansion_to_propagate, true
#ifdef SLIC3R_DEBUG
            , "top_contact_polygons4", iRun, layer_id, layer.print_z
#endif // SLIC3R_DEBUG
            ));
        Polygons new_polygons;
        bool needs_union = ! new_layer.polygons.empty();
        if (reduce_interfaces) {
            // 2) infill polygons, expand them by half the extrusion width + a tiny bit of extra.
            // Reduce the amount of dense interfaces: Do not generate dense interfaces below overhangs with 60% overhang of the extrusions.
            Polygons dense_interface_polygons = diff(enforcer_polygons, lower_layer_polygons_for_dense_interface());
            if (! dense_interface_polygons.empty()) {
                dense_interface_polygons =
                    diff(
                        // Regularize the contour.
                        expand(dense_interface_polygons, no_interface_offset * 0.1f),
                        slices_margin.all_polygons);
                // Support islands, to be stretched into a grid.
                //FIXME The regularization of dense_interface_polygons above may stretch dense_interface_polygons outside of the contact polygons,
                // thus some dense interface areas may not get supported. Trim the excess with contact_polygons at the following line.
                // See for example GH #4874.
                Polygons dense_interface_polygons_trimmed = intersection(dense_interface_polygons, *new_layer.enforcer_polygons);
                SupportGridPattern support_grid_pattern(&dense_interface_polygons_trimmed, &slices_margin.all_polygons, grid_params);
                // Extend the polygons to extrude with the contact polygons of support enforcers.
                new_polygons = support_grid_pattern.extract_support(grid_params.expansion_to_slice, false
    #ifdef SLIC3R_DEBUG
                    , "top_contact_polygons5", iRun, layer_id, layer.print_z
    #endif // SLIC3R_DEBUG
                    );
            }
        } else {
            new_polygons = support_grid_pattern.extract_support(grid_params.expansion_to_slice, true
    #ifdef SLIC3R_DEBUG
                , "top_contact_polygons6", iRun, layer_id, layer.print_z
    #endif // SLIC3R_DEBUG
                );
        }
        append(new_layer.polygons, std::move(new_polygons));
        if (needs_union)
            new_layer.polygons = union_(new_layer.polygons);
    }

#ifdef SLIC3R_DEBUG
    SVG::export_expolygons(debug_out_path("support-top-contacts-final0-run%d-layer%d-z%f.svg", iRun, layer_id, layer.print_z),
        { { { union_ex(lower_layer_polygons) },               { "lower_layer_polygons",       "gray",   0.2f } },
            { { union_ex(*new_layer.contact_polygons) },      { "new_layer.contact_polygons", "yellow", 0.5f } },
            { { union_ex(contact_polygons) },                 { "contact_polygons",           "blue",   0.5f } },
            { { union_ex(overhang_polygons) },                { "overhang_polygons",          "green",  0.5f } },
            { { union_safety_offset_ex(new_layer.polygons) }, { "new_layer.polygons",         "red",    "black", "", scaled<coord_t>(0.1f), 0.5f } } });
#endif /* SLIC3R_DEBUG */

    // Even after the contact layer was expanded into a grid, some of the contact islands may be too tiny to be extruded.
    // Remove those tiny islands from new_layer.polygons and new_layer.contact_polygons.
                    
    // Store the overhang polygons.
    // The overhang polygons are used in the path generator for planning of the contact loops.
    // if (this->has_contact_loops()). Compared to "polygons", "overhang_polygons" are snug.
    new_layer.overhang_polygons = std::make_unique<Polygons>(std::move(overhang_polygons));
    if (! enforcer_polygons.empty())
        new_layer.enforcer_polygons = std::make_unique<Polygons>(std::move(enforcer_polygons));
}

// Merge close contact layers conservatively: If two layers are closer than the minimum allowed print layer height (the min_layer_height parameter),
// the top contact layer is merged into the bottom contact layer.
static void merge_contact_layers(const SlicingParameters &slicing_params, double support_layer_height_min, SupportGeneratorLayersPtr &layers)
{
    // Sort the layers, as one layer may produce bridging and non-bridging contact layers with different print_z.
    std::sort(layers.begin(), layers.end(), [](const SupportGeneratorLayer *l1, const SupportGeneratorLayer *l2) { return l1->print_z < l2->print_z; });

    int i = 0;
    int k = 0;
    {
        // Find the span of layers, which are to be printed at the first layer height.
        int j = 0;
        for (; j < (int)layers.size() && layers[j]->print_z < slicing_params.first_print_layer_height + support_layer_height_min - EPSILON; ++ j);
        if (j > 0) {
            // Merge the layers layers (0) to (j - 1) into the layers[0].
            SupportGeneratorLayer &dst = *layers.front();
            for (int u = 1; u < j; ++ u)
                dst.merge(std::move(*layers[u]));
            // Snap the first layer to the 1st layer height.
            dst.print_z  = slicing_params.first_print_layer_height;
            dst.height   = slicing_params.first_print_layer_height;
            dst.bottom_z = 0;
            ++ k;
        }
        i = j;
    }
    for (; i < int(layers.size()); ++ k) {
        // Find the span of layers closer than m_support_layer_height_min.
        int j = i + 1;
        coordf_t zmax = layers[i]->print_z + support_layer_height_min + EPSILON;
        for (; j < (int)layers.size() && layers[j]->print_z < zmax; ++ j) ;
        if (i + 1 < j) {
            // Merge the layers layers (i + 1) to (j - 1) into the layers[i].
            SupportGeneratorLayer &dst = *layers[i];
            for (int u = i + 1; u < j; ++ u)
                dst.merge(std::move(*layers[u]));
        }
        if (k < i)
            layers[k] = layers[i];
        i = j;
    }
    if (k < (int)layers.size())
        layers.erase(layers.begin() + k, layers.end());
}


struct OverhangCluster {
    std::map<int, std::vector<ExPolygon*>> layer_overhangs;
    ExPolygons merged_overhangs_dilated;
    int min_layer = 1e7;
    int max_layer = 0;
    coordf_t offset_scaled = 0;
    bool is_cantilever = false;
    bool is_sharp_tail = false;
    bool is_small_overhang = false;

    OverhangCluster(ExPolygon* overhang, int layer_nr, coordf_t offset_scaled) {
        this->offset_scaled = offset_scaled;
        insert(overhang, layer_nr);
    }

    void insert(ExPolygon* overhang_new, int layer_nr) {
        if (layer_overhangs.find(layer_nr) != layer_overhangs.end()) {
            layer_overhangs[layer_nr].push_back(overhang_new);
        }
        else {
            layer_overhangs.emplace(layer_nr, std::vector<ExPolygon*>{ overhang_new });
        }
        ExPolygons overhang_dilated = offset_scaled > EPSILON ? offset_ex(*overhang_new, offset_scaled) : ExPolygons{ *overhang_new };
        if (!overhang_dilated.empty())
            merged_overhangs_dilated = union_ex(merged_overhangs_dilated, overhang_dilated);
        min_layer = std::min(min_layer, layer_nr);
        max_layer = std::max(max_layer, layer_nr);
    }

    int height() {
        return max_layer - min_layer + 1;
    }

    bool intersects(const ExPolygon& overhang_new, int layer_nr) {
        if (layer_nr < 1)
            return false;

        //auto it = layer_overhangs.find(layer_nr - 1);
        //if (it == layer_overhangs.end())
        //    return false;
        //ExPolygons overhangs_lower;
        //for (ExPolygon* poly : it->second) {
        //    overhangs_lower.push_back(*poly);
        //}
        if (layer_nr<min_layer - 1 || layer_nr>max_layer + 1)
            return false;
        const ExPolygons overhang_dilated = offset_ex(overhang_new, offset_scaled);
        return overlaps(overhang_dilated, merged_overhangs_dilated);
    }
};

static OverhangCluster* add_overhang(std::vector<OverhangCluster>& clusters, ExPolygon* overhang, int layer_nr, coordf_t offset_scaled) {
    OverhangCluster* cluster = nullptr;
    bool found = false;
    for (int i = 0; i < clusters.size(); i++) {
        auto cluster_i = &clusters[i];
        if (cluster_i->intersects(*overhang, layer_nr)) {
            cluster_i->insert(overhang, layer_nr);
            cluster = cluster_i;
            break;
        }
    }
    if (!cluster) {
        cluster = &clusters.emplace_back(overhang, layer_nr, offset_scaled);
    }
    return cluster;
};

// Generate top contact layers supporting overhangs.
// For a soluble interface material synchronize the layer heights with the object, otherwise leave the layer height undefined.
// If supports over bed surface only are requested, don't generate contact layers over an object.
SupportGeneratorLayersPtr PrintObjectSupportMaterial::top_contact_layers(
    const PrintObject &object, const std::vector<Polygons> &buildplate_covered, SupportGeneratorLayerStorage &layer_storage) const
{
#ifdef SLIC3R_DEBUG
    static int iRun = 0;
    ++ iRun; 
    #define SLIC3R_IRUN , iRun
#endif /* SLIC3R_DEBUG */

    // BBS: tree support is selected so normal supports need not be generated.
    // Note we still need to go through the following steps if support is disabled but raft is enabled.
    if (m_object_config->enable_support.value && (m_object_config->support_type.value != stNormalAuto && m_object_config->support_type.value != stNormal)) {
        return SupportGeneratorLayersPtr();
    }

    // Slice support enforcers / support blockers.
    SupportAnnotations annotations(object, buildplate_covered,
                                   scaled<float>(0.5 * m_support_params.support_material_flow.width()));

    // Output layers, sorted by top Z.
    SupportGeneratorLayersPtr contact_out;

    BOOST_LOG_TRIVIAL(debug) << "PrintObjectSupportMaterial::top_contact_layers() in parallel - start";
    // Determine top contact areas.
    // If generating raft only (no support), only calculate top contact areas for the 0th layer.
    // If having a raft, start with 0th layer, otherwise with 1st layer.
    // Note that layer_id < layer->id when raft_layers > 0 as the layer->id incorporates the raft layers.
    // So layer_id == 0 means first object layer and layer->id == 0 means first print layer if there are no explicit raft layers.
    size_t num_layers = this->has_support() ? object.layer_count() : 1;
    // For each overhang layer, two supporting layers may be generated: One for the overhangs extruded with a bridging flow, 
    // and the other for the overhangs extruded with a normal flow.
    contact_out.assign(num_layers * 2, nullptr);

    std::vector<ExPolygons> overhangs_per_layers(num_layers);
    // NEOTKO_WAVESUPPORT_TAG — bugfix (2026-07-11, found via WaveSupport debug session, ported back
    // here since it's a general Normal-support bug, not specific to WaveSupport). Layer 0 is always
    // compared against an EMPTY lower_layer_polygons a few lines below (layer_id == 0 ? Polygons()
    // : ...), which is the geometrically correct thing to do when nothing is physically below the
    // object's first sliced layer. But layer 0 was only ever included in this loop when a raft is
    // configured — for a non-raft object that doesn't rest on the bed (LibreMode floating objects;
    // an assembled multi-part object with one part elevated in Z), the entire underside of the
    // first layer is a 100%-unsupported overhang that this loop never even looks at, so no support
    // gets generated under it. Purely geometric check (bottom_z() > bed), independent of any
    // LibreMode/floating-mode flag — correct for any reason the first layer isn't on the bed.
    const bool first_layer_floating = !object.layers().empty()
        && object.layers().front()->bottom_z() > EPSILON;
    size_t layer_id_start = (this->has_raft() || first_layer_floating) ? 0 : 1;
    // NEOTKO_GRAVITY_TAG s226 — Fase 4: the real floor of this object (top of any OTHER object it
    // rests on), object-local, per object-layer. Empty unless Gravity is active → zero cost.
    // Computed once here (single-threaded) so the parallel_for only reads it. OR-ed into
    // lower_layer_polygons below so a face resting on a neighbour is not flagged as an overhang
    // needing support — the neighbour's top IS its ground, like the bed. Complements s225 A1
    // (which stops support from being BUILT inside a neighbour); this stops it being REQUESTED.
    const std::vector<Polygons> gravity_floor = Gravity::foreign_floor(object);
     // main part of overhang detection can be parallel
    tbb::parallel_for(tbb::blocked_range<size_t>(layer_id_start, num_layers),
        [&](const tbb::blocked_range<size_t>& range) {
            for (size_t layer_id = range.begin(); layer_id < range.end(); layer_id++) {
                const Layer& layer = *object.layers()[layer_id];
                Polygons            lower_layer_polygons = (layer_id == 0) ? Polygons() : to_polygons(object.layers()[layer_id - 1]->lslices);
                // NEOTKO_GRAVITY_TAG s226 — Fase 4: add the foreign floor under THIS layer, so
                // detect_overhangs treats it as supported ground (no-op if gravity_floor empty).
                if (layer_id < gravity_floor.size() && !gravity_floor[layer_id].empty())
                    append(lower_layer_polygons, gravity_floor[layer_id]);

                overhangs_per_layers[layer_id] = detect_overhangs(layer, layer_id, lower_layer_polygons, *m_print_config, *m_object_config, annotations, m_support_params.gap_xy
#ifdef SLIC3R_DEBUG
                    , iRun
#endif // SLIC3R_DEBUG
                );

                if (object.print()->canceled())
                    break;
            }
        }
    ); // end tbb::parallel_for

    if (object.print()->canceled())
        return SupportGeneratorLayersPtr();

    // check if the sharp tails should be extended higher
    bool detect_first_sharp_tail_only = false;
    const coordf_t extrusion_width = m_object_config->line_width.get_abs_value(object.print()->config().nozzle_diameter.get_at(object.config().support_interface_filament-1));
    const coordf_t extrusion_width_scaled = scale_(extrusion_width);
    if (is_auto(m_object_config->support_type.value) && g_config_support_sharp_tails && !detect_first_sharp_tail_only) {
        for (size_t layer_nr = layer_id_start; layer_nr < num_layers; layer_nr++) {
            if (object.print()->canceled())
                break;

            const Layer* layer = object.get_layer(layer_nr);
            const Layer* lower_layer = layer->lower_layer;
            if (!lower_layer)
                continue;

            // BBS detect sharp tail
            const ExPolygons& lower_layer_sharptails = lower_layer->sharp_tails;
            const auto& lower_layer_sharptails_height = lower_layer->sharp_tails_height;
            for (const ExPolygon& expoly : layer->lslices) {
                bool  is_sharp_tail = false;
                float accum_height = layer->height;
                do {
                    // 2. something below
                    // check whether this is above a sharp tail region.

                    // 2.1 If no sharp tail below, this is considered as common region.
                    ExPolygons supported_by_lower = intersection_ex({ expoly }, lower_layer_sharptails);
                    if (supported_by_lower.empty()) {
                        is_sharp_tail = false;
                        break;
                    }

                    // 2.2 If sharp tail below, check whether it support this region enough.
#if 0
                    // judge by area isn't reliable, failure cases include 45 degree rotated cube
                    float       supported_area = area(supported_by_lower);
                    if (supported_area > area_thresh_well_supported) {
                        is_sharp_tail = false;
                        break;
                    }
#endif
                    BoundingBox bbox = get_extents(supported_by_lower);
                    if (bbox.size().x() > length_thresh_well_supported && bbox.size().y() > length_thresh_well_supported) {
                        is_sharp_tail = false;
                        break;
                    }

                    // 2.3 check whether sharp tail exceed the max height
                    for (size_t i = 0; i < lower_layer_sharptails_height.size();i++) {
                        if (lower_layer_sharptails[i].overlaps(expoly)) {
                            accum_height += lower_layer_sharptails_height[i];
                            break;
                        }
                    }
                    if (accum_height > sharp_tail_max_support_height) {
                        is_sharp_tail = false;
                        break;
                    }

                    // 2.4 if the area grows fast than threshold, it get connected to other part or
                    // it has a sharp slop and will be auto supported.
                    ExPolygons new_overhang_expolys = diff_ex({ expoly }, lower_layer_sharptails);
                    Point size_diff = get_extents(new_overhang_expolys).size() - get_extents(lower_layer_sharptails).size();
                    if (size_diff.both_comp(Point(scale_(5), scale_(5)), ">") || !offset_ex(new_overhang_expolys, -5.0 * extrusion_width_scaled).empty()) {
                        is_sharp_tail = false;
                        break;
                    }

                    // 2.5 mark the expoly as sharptail
                    is_sharp_tail = true;
                } while (0);

                if (is_sharp_tail) {
                    ExPolygons overhang = diff_ex({ expoly }, lower_layer->lslices);
                    layer->sharp_tails.push_back(expoly);
                    layer->sharp_tails_height.push_back( accum_height );

                    // Apply the "support blockers".
                    if (!annotations.blockers_layers.empty() && !annotations.blockers_layers[layer_nr].empty()) {
                        const auto& blocker = annotations.blockers_layers[layer_nr];
                        overhang            = diff_ex(overhang, blocker);
                    }

                    append(overhangs_per_layers[layer_nr], overhang);
                }

            }
        }
    }

    if (object.print()->canceled())
        return SupportGeneratorLayersPtr();

    // BBS group overhang clusters
    const bool config_remove_small_overhangs = m_object_config->support_remove_small_overhang.value;
    if (config_remove_small_overhangs) {
        std::vector<OverhangCluster> clusters;
      double fw_scaled = scale_(extrusion_width);
        std::set<ExPolygon*> removed_overhang;

        for (size_t layer_id = layer_id_start; layer_id < num_layers; layer_id++) {
            const Layer* layer = object.get_layer(layer_id);
            for (auto& overhang : overhangs_per_layers[layer_id]) {
                OverhangCluster* cluster = add_overhang(clusters, &overhang, layer_id, fw_scaled);
                if (overlaps({ overhang }, layer->cantilevers))
                    cluster->is_cantilever = true;
            }
        }

        for (OverhangCluster& cluster : clusters) {
            // 3. check whether the small overhang is sharp tail
            cluster.is_sharp_tail = false;
            for (size_t layer_id = cluster.min_layer; layer_id <= cluster.max_layer; layer_id++) {
                const Layer* layer = object.get_layer(layer_id);
                if (overlaps(layer->sharp_tails, cluster.merged_overhangs_dilated)) {
                    cluster.is_sharp_tail = true;
                    break;
                }
            }

            if (!cluster.is_sharp_tail && !cluster.is_cantilever) {
                // 2. check overhang cluster size is small
                cluster.is_small_overhang = false;
                auto erode1 = offset_ex(cluster.merged_overhangs_dilated, -1.0 * fw_scaled);
                Point bbox_sz = get_extents(erode1).size();
                if (bbox_sz.x() < 2 * fw_scaled || bbox_sz.y() < 2 * fw_scaled) {
                    cluster.is_small_overhang = true;
                }
            }

#ifdef SUPPORT_TREE_DEBUG_TO_SVG
            const Layer* layer1 = object.get_layer(cluster.min_layer);
            BoundingBox bbox = get_extents(cluster.merged_overhangs_dilated);
            bbox.merge(get_extents(layer1->lslices));
            SVG svg(format("SVG/overhangCluster_%s_%s_tail=%s_cantilever=%s_small=%s.svg", cluster.min_layer, layer1->print_z, cluster.is_sharp_tail, cluster.is_cantilever, cluster.is_small_overhang), bbox);
            if (svg.is_opened()) {
                svg.draw(layer1->lslices, "red");
                svg.draw(cluster.merged_overhangs_dilated, "blue");
            }
#endif

            // 5. remove small overhangs
            if (cluster.is_small_overhang) {
                for (auto overhangs : cluster.layer_overhangs) {
                    for (auto* poly : overhangs.second)
                        removed_overhang.insert(poly);
                }
            }
        }

        for (size_t layer_id = layer_id_start; layer_id < num_layers; layer_id++) {
            auto& layer_overhangs = overhangs_per_layers[layer_id];
            if (layer_overhangs.empty())
                continue;

            for (int poly_idx = 0; poly_idx < layer_overhangs.size(); poly_idx++) {
                auto* overhang = &layer_overhangs[poly_idx];
                if (removed_overhang.find(overhang) != removed_overhang.end()) {
                    overhang->clear();
                }
            }
        }
    }

    if (object.print()->canceled())
        return SupportGeneratorLayersPtr();

    for (size_t layer_id = layer_id_start; layer_id < num_layers; layer_id++) {
        const Layer& layer = *object.layers()[layer_id];
        Polygons            overhang_polygons = to_polygons(overhangs_per_layers[layer_id]);
        Polygons            lower_layer_polygons = (layer_id == 0) ? Polygons() : to_polygons(object.layers()[layer_id - 1]->lslices);
        SlicesMarginCache   slices_margin;

        auto [contact_polygons, enforcer_polygons, no_interface_offset] =
            detect_contacts(layer, layer_id, overhang_polygons, lower_layer_polygons, *m_print_config, *m_object_config, annotations, slices_margin, m_support_params.gap_xy
#ifdef SLIC3R_DEBUG
                , iRun
#endif // SLIC3R_DEBUG
            );

        // Now apply the contact areas to the layer where they need to be made.
        if (!contact_polygons.empty() || !overhang_polygons.empty()) {
            // Allocate the two empty layers.
            auto [new_layer, bridging_layer] = new_contact_layer(*m_print_config, *m_object_config, m_slicing_params, m_support_params.support_layer_height_min, layer, layer_storage);
            if (new_layer) {
                // Fill the non-bridging layer with polygons.
                fill_contact_layer(*new_layer, layer_id, m_slicing_params,
                    *m_object_config, slices_margin, overhang_polygons, contact_polygons, enforcer_polygons, lower_layer_polygons,
                    m_support_params.support_material_flow, no_interface_offset
#ifdef SLIC3R_DEBUG
                    , iRun, layer
#endif // SLIC3R_DEBUG
                );
                // Insert new layer even if there is no interface generated: Likely the support angle is not steep enough to require dense interface,
                // however generating a sparse support will be useful for the object stability.
                // if (! new_layer->polygons.empty())
                contact_out[layer_id * 2] = new_layer;
                if (bridging_layer != nullptr) {
                    bridging_layer->polygons = new_layer->polygons;
                    bridging_layer->contact_polygons = std::make_unique<Polygons>(*new_layer->contact_polygons);
                    bridging_layer->overhang_polygons = std::make_unique<Polygons>(*new_layer->overhang_polygons);
                    if (new_layer->enforcer_polygons)
                        bridging_layer->enforcer_polygons = std::make_unique<Polygons>(*new_layer->enforcer_polygons);
                    contact_out[layer_id * 2 + 1] = bridging_layer;
                }
            }
        }
    }

    // Compress contact_out, remove the nullptr items.
    remove_nulls(contact_out);

    // Merge close contact layers conservatively: If two layers are closer than the minimum allowed print layer height (the min_layer_height parameter),
    // the top contact layer is merged into the bottom contact layer.
    merge_contact_layers(m_slicing_params, m_support_params.support_layer_height_min, contact_out);

    BOOST_LOG_TRIVIAL(debug) << "PrintObjectSupportMaterial::top_contact_layers() in parallel - end";

    return contact_out;
}

// Find the bottom contact layers above the top surfaces of this layer.
static inline SupportGeneratorLayer* detect_bottom_contacts(
    const SlicingParameters                          &slicing_params,
    const SupportParameters                          &support_params,
    const PrintObject                                &object,
    const Layer                                      &layer,
    // Existing top contact layers, to which this newly created bottom contact layer will be snapped to guarantee a minimum layer height.
    const SupportGeneratorLayersPtr    &top_contacts,
    // First top contact layer index overlapping with this new bottom interface layer.
    size_t                                            contact_idx,
    // To allocate a new layer from.
    SupportGeneratorLayerStorage                     &layer_storage,
    // To trim the support areas above this bottom interface layer with this newly created bottom interface layer.
    std::vector<Polygons>                            &layer_support_areas,
    // Support areas projected from top to bottom, starting with top support interfaces.
    const Polygons                                   &supports_projected
#ifdef SLIC3R_DEBUG
    , size_t                                          iRun
    , const Polygons                                 &polygons_new
#endif // SLIC3R_DEBUG
    )
{
    Polygons top = collect_region_slices_by_type(layer, stTop);
#ifdef SLIC3R_DEBUG
    SVG::export_expolygons(debug_out_path("support-bottom-layers-raw-%d-%lf.svg", iRun, layer.print_z),
        { { { union_ex(top) },                                { "top",            "blue",    0.5f } },
            { { union_safety_offset_ex(supports_projected) }, { "overhangs",      "magenta", 0.5f } },
            { layer.lslices,                                  { "layer.lslices",  "green",   0.5f } },
            { { union_safety_offset_ex(polygons_new) },       { "polygons_new",   "red", "black", "", scaled<coord_t>(0.1f), 0.5f } } });
#endif /* SLIC3R_DEBUG */

    // Now find whether any projection of the contact surfaces above layer.print_z not yet supported by any 
    // top surfaces above layer.print_z falls onto this top surface. 
    // Touching are the contact surfaces supported exclusively by this top surfaces.
    // Don't use a safety offset as it has been applied during insertion of polygons.
    if (top.empty())
        return nullptr;

    Polygons touching = intersection(top, supports_projected);
    if (touching.empty())
        return nullptr;

    assert(layer.id() >= slicing_params.raft_layers());
    size_t layer_id  = layer.id() - slicing_params.raft_layers();

    // Allocate a new bottom contact layer.
    SupportGeneratorLayer &layer_new = layer_storage.allocate_unguarded(SupporLayerType::BottomContact);
    // Grow top surfaces so that interface and support generation are generated
    // with some spacing from object - it looks we don't need the actual
    // top shapes so this can be done here
    Layer* upper_layer = layer.upper_layer;
    if (object.print()->config().independent_support_layer_height) {
        // If the layer is extruded with no bridging flow, support just the normal extrusions.
        layer_new.height = slicing_params.soluble_interface ?
            // Align the interface layer with the object's layer height.
            upper_layer->height :
            // Place a bridge flow interface layer or the normal flow interface layer over the top surface.
            support_params.support_material_bottom_interface_flow.height();
        layer_new.print_z = slicing_params.soluble_interface ? upper_layer->print_z :
            layer.print_z + layer_new.height + slicing_params.gap_object_support;
    }
    else {
        upper_layer = sync_gap_with_object_layer(layer, slicing_params.gap_object_support, false);
        layer_new.height = upper_layer->height;
        layer_new.print_z = upper_layer->print_z;
    }
    layer_new.bottom_z = layer.print_z;
    layer_new.idx_object_layer_below = layer_id;
    layer_new.bridging = !slicing_params.soluble_interface && object.config().thick_bridges;
    //FIXME how much to inflate the bottom surface, as it is being extruded with a bridging flow? The following line uses a normal flow.
    layer_new.polygons = expand(touching, float(support_params.support_material_flow.scaled_width()), SUPPORT_SURFACES_OFFSET_PARAMETERS);

    if (! slicing_params.soluble_interface) {
        // Walk the top surfaces, snap the top of the new bottom surface to the closest top of the top surface,
        // so there will be no support surfaces generated with thickness lower than m_support_layer_height_min.
        for (size_t top_idx = size_t(std::max<int>(0, contact_idx));
            top_idx < top_contacts.size() && top_contacts[top_idx]->print_z < layer_new.print_z + support_params.support_layer_height_min + EPSILON;
            ++ top_idx) {
            if (top_contacts[top_idx]->print_z > layer_new.print_z - support_params.support_layer_height_min - EPSILON) {
                // A top layer has been found, which is close to the new bottom layer.
                coordf_t diff = layer_new.print_z - top_contacts[top_idx]->print_z;
                assert(std::abs(diff) <= support_params.support_layer_height_min + EPSILON);
                if (diff > 0.F) {
                    if (layer_new.height - diff > support_params.support_layer_height_min) {
                        // The top contact layer is below this layer. Make the bridging layer thinner to align with the existing top layer.
                        assert(diff < layer_new.height + EPSILON);
                        assert(layer_new.height - diff >= support_params.support_layer_height_min - EPSILON);
                        layer_new.print_z = top_contacts[top_idx]->print_z;
                        layer_new.height -= diff;
                    }
                    else {
                        // BBS: The trimmed layer height is smaller than support_layer_height_min. Walk to the next top contact layer.
                        continue;
                    }
                }
                else {
                    // The top contact layer is above this layer. One may either make this layer thicker or thinner.
                    // By making the layer thicker, one will decrease the number of discrete layers with the price of extruding a bit too thick bridges.
                    // By making the layer thinner, one adds one more discrete layer.
                    layer_new.print_z = top_contacts[top_idx]->print_z;
                    layer_new.height -= diff;
                }
                break;
            }
        }
    }

#ifdef SLIC3R_DEBUG
    Slic3r::SVG::export_expolygons(
        debug_out_path("support-bottom-contacts-%d-%lf.svg", iRun, layer_new.print_z),
        union_ex(layer_new.polygons));
#endif /* SLIC3R_DEBUG */

    // Trim the already created base layers above the current layer intersecting with the new bottom contacts layer.
    //FIXME Maybe this is no more needed, as the overlapping base layers are trimmed by the bottom layers at the final stage?
    touching = expand(touching, float(SCALED_EPSILON));
    for (int layer_id_above = layer_id + 1; layer_id_above < int(object.total_layer_count()); ++ layer_id_above) {
        const Layer &layer_above = *object.layers()[layer_id_above];
        if (layer_above.print_z > layer_new.print_z - EPSILON)
            break;
        if (Polygons &above = layer_support_areas[layer_id_above]; ! above.empty()) {
#ifdef SLIC3R_DEBUG
            SVG::export_expolygons(debug_out_path("support-support-areas-raw-before-trimming-%d-with-%f-%lf.svg", iRun, layer.print_z, layer_above.print_z),
                { { { union_ex(touching) },              { "touching", "blue", 0.5f } },
                    { { union_safety_offset_ex(above) }, { "above",    "red", "black", "", scaled<coord_t>(0.1f), 0.5f } } });
#endif /* SLIC3R_DEBUG */
            above = diff(above, touching);
#ifdef SLIC3R_DEBUG
            Slic3r::SVG::export_expolygons(
                debug_out_path("support-support-areas-raw-after-trimming-%d-with-%f-%lf.svg", iRun, layer.print_z, layer_above.print_z),
                union_ex(above));
#endif /* SLIC3R_DEBUG */
        }
    }

    return &layer_new;
}

// Returns polygons to print + polygons to propagate downwards.
// Called twice: First for normal supports, possibly trimmed by "on build plate only", second for support enforcers not trimmed by "on build plate only".
static inline std::pair<Polygons, Polygons> project_support_to_grid(const Layer &layer, const SupportGridParams &grid_params, const Polygons &overhangs, Polygons *layer_buildplate_covered
#ifdef SLIC3R_DEBUG 
    , size_t iRun, size_t layer_id, const char *debug_name
#endif /* SLIC3R_DEBUG */
)
{
    // Remove the areas that touched from the projection that will continue on next, lower, top surfaces.
//            Polygons trimming = union_(to_polygons(layer.slices), touching, true);
    Polygons trimming = layer_buildplate_covered ? std::move(*layer_buildplate_covered) : offset(layer.lslices, float(SCALED_EPSILON));
    Polygons overhangs_projection = diff(overhangs, trimming);

#ifdef SLIC3R_DEBUG
    SVG::export_expolygons(debug_out_path("support-support-areas-%s-raw-%d-%lf.svg", debug_name, iRun, layer.print_z),
        { { { union_ex(trimming) },                           { "trimming",               "blue", 0.5f } },
          { { union_safety_offset_ex(overhangs_projection) }, { "overhangs_projection",   "red", "black", "", scaled<coord_t>(0.1f), 0.5f } } });
#endif /* SLIC3R_DEBUG */

    remove_sticks(overhangs_projection);
    remove_degenerate(overhangs_projection);

#ifdef SLIC3R_DEBUG
    SVG::export_expolygons(debug_out_path("support-support-areas-%s-raw-cleaned-%d-%lf.svg", debug_name, iRun, layer.print_z),
        { { { union_ex(trimming) },              { "trimming",             "blue", 0.5f } },
          { { union_ex(overhangs_projection) },  { "overhangs_projection", "red", "black", "", scaled<coord_t>(0.1f), 0.5f } } });
#endif /* SLIC3R_DEBUG */

    SupportGridPattern support_grid_pattern(&overhangs_projection, &trimming, grid_params);
    tbb::task_group task_group_inner;

    std::pair<Polygons, Polygons> out;

    // 1) Cache the slice of a support volume. The support volume is expanded by 1/2 of support material flow spacing
    // to allow a placement of suppot zig-zag snake along the grid lines.
    task_group_inner.run([&grid_params, &support_grid_pattern, &out
#ifdef SLIC3R_DEBUG 
        , &layer, layer_id, iRun, debug_name
#endif /* SLIC3R_DEBUG */
    ] {
            out.first = support_grid_pattern.extract_support(grid_params.expansion_to_slice, true
#ifdef SLIC3R_DEBUG
                , (std::string(debug_name) + "_support_area").c_str(), iRun, layer_id, layer.print_z
#endif // SLIC3R_DEBUG
            );
#ifdef SLIC3R_DEBUG
            Slic3r::SVG::export_expolygons(
                debug_out_path("support-layer_support_area-gridded-%s-%d-%lf.svg", debug_name, iRun, layer.print_z),
                union_ex(out.first));
#endif /* SLIC3R_DEBUG */
        });

    // 2) Support polygons will be projected down. To keep the interface and base layers from growing, return a contour a tiny bit smaller than the grid cells.
    task_group_inner.run([&grid_params, &support_grid_pattern, &out
#ifdef SLIC3R_DEBUG 
        , &layer, layer_id, &overhangs_projection, &trimming, iRun, debug_name
#endif /* SLIC3R_DEBUG */
    ] {
            out.second = support_grid_pattern.extract_support(grid_params.expansion_to_propagate, true
#ifdef SLIC3R_DEBUG
                , "support_projection", iRun, layer_id, layer.print_z
#endif // SLIC3R_DEBUG
            );
#ifdef SLIC3R_DEBUG
            Slic3r::SVG::export_expolygons(
                debug_out_path("support-projection_new-gridded-%d-%lf.svg", iRun, layer.print_z),
                union_ex(out.second));
#endif /* SLIC3R_DEBUG */
#ifdef SLIC3R_DEBUG
            SVG::export_expolygons(debug_out_path("support-projection_new-gridded-%d-%lf.svg", iRun, layer.print_z),
                { { { union_ex(trimming) },                             { "trimming",               "gray", 0.5f } },
                    { { union_safety_offset_ex(overhangs_projection) }, { "overhangs_projection",   "blue", 0.5f } },
                    { { union_safety_offset_ex(out.second) },           { "projection_new", "red",  "black", "", scaled<coord_t>(0.1f), 0.5f } } });
#endif /* SLIC3R_DEBUG */
        });

    task_group_inner.wait();
    return out;
}

// Generate bottom contact layers supporting the top contact layers.
// For a soluble interface material synchronize the layer heights with the object, 
// otherwise set the layer height to a bridging flow of a support interface nozzle.

// NEOTKO_SUPPORTZONES_TAG s284 — F0, the corridor gate.
// docs/FUTURE/SUPPORT_ZONES_PLAN.md §3 (the physics), §4.2 (how the column descends), §6 F0.
//
// Today the shape of an enforcer block BELOW the object is thrown away: the block only acts as a
// roof ("what to support") and the column falls straight down. Here it also acts as a CORRIDOR
// ("where the column may descend"), translating the accumulated projection layer by layer along
// the axis the block itself describes.
//
// §4.3: with no zones drawn there is no corridor and nothing is touched, so the result stays
// byte-identical to today. That is the first regression test of every phase.

// NEOTKO_SUPPORTZONES_TAG s286 — the k of §3 moved to Feature/SupportZones/SupportZoneProbe.hpp.
// It left this file the moment a SECOND caller needed it: the gizmo paints the strip you are
// allowed to land in from the same number the loop below clamps with, so the editor cannot promise
// a lean the engine will not follow. Aliased rather than re-typed so the name still reads locally
// and there is exactly one place to change when the comDevelop key finally exists.
static constexpr double SUPPORT_CORRIDOR_K = SupportZones::SUPPORT_CORRIDOR_K;

// NEOTKO_SUPPORTZONES_TAG s299d — cuántas capas por encima del fondo de una zona siguen contando
// como "el aterrizaje". Tres es lo que hace falta para que una repisa a la que el usuario apuntó de
// verdad se agarre aunque el bloque acabe un pelo por encima de ella; más que eso empieza a coger
// repisas que nadie pidió.
static constexpr int ZONE_LANDING_LAYERS = 3;

// NEOTKO_SUPPORTZONES_TAG 24dic — el radio al que engorda una rama fina del tronco, en anchos de línea.
// 3,5 líneas de 0,42 son 1,5 mm: una rama de 3 mm, que se imprime con un par de vueltas y aguanta 45°.
static constexpr double TRUNK_BODY_LINES = 3.5;

// Area-weighted centroid of a polygon set, in scaled coordinates.
// ⚠️ §4.2: a single global centroid lies as soon as the corridor forks. For F0 (one block, one
// corridor) it is enough; from F2 on, connected components have to be paired up first.
static Vec2d support_corridor_centroid(const Polygons &polys)
{
    double  area_total = 0.;
    Vec2d   acc        = Vec2d::Zero();
    for (const Polygon &poly : polys) {
        if (poly.size() < 3)
            continue;
        const double a = std::abs(poly.area());
        if (a <= 0.)
            continue;
        const Point c = poly.centroid();
        acc        += Vec2d(double(c.x()), double(c.y())) * a;
        area_total += a;
    }
    return (area_total > 0.) ? Vec2d(acc / area_total) : Vec2d::Zero();
}

// NEOTKO_SUPPORTZONES_TAG s286 F2 — §4.2, the connected-component pairing.
//
// The global centroid above is exact while the corridor is a single blob, which is the case for
// every corridor built as a loft from one polygon to another (§4-bis.1) and was the case F0 was
// verified on. It starts lying the moment a zone slices into two islands on one layer — a forked
// block, a block that grazes a hole in the object — because a single centroid then reports the
// motion of the pair's balance point instead of the motion of either island.
//
// So: pair the islands, one delta each. Partner = the island below with the largest overlap; with
// no overlap at all, the nearest centroid, which is what a corridor that steps sideways faster
// than it is wide looks like. Ties break by index, and the index comes from union_ex, so the
// answer does not depend on how the polygons happened to be ordered upstream (lesson s236→s243:
// an order-dependent result is a business rule, not a detail).
struct CorridorShift {
    ExPolygon above;   // the corridor island at layer i+1
    Vec2d     v;       // centroid(partner at layer i) - centroid(above)
};

// NEOTKO_SUPPORTZONES_TAG s301 — EL REPARTO ENTRE TOCONES SE HACE POR ÁREA, NO POR ISLA.
//
// 🚨 Ésta es la corrección que salvó el caso del donut, y la trampa no se ve hasta que se dibuja.
// El §8 del estudio dice «con dos tocones las islas se reparten solas», y eso es cierto para el
// emparejamiento del corredor —que trabaja sobre islas ya separadas— pero NO para el tramo guiado:
// al pintar el interior del centro de un toro, la proyección es un ANILLO, o sea UNA sola isla con
// un agujero. Mandar la isla entera al tocón más cercano se llevaría el anillo completo hacia un
// lado y el lado contrario no llegaría nunca — justo el fallo que los dos tocones existen para
// evitar.
//
// 🔑 Así que se parte el PLANO, no la lista de islas: cada tocón se queda con los puntos que le
// caen más cerca que a cualquier otro, que es su celda de Voronoi. Con dos tocones eso es la
// mediatriz, y el anillo se corta solo en dos medias lunas que se van cada una a la suya. Con uno
// la celda es todo, así que el caso simple no cambia ni una línea.
//
// Se construye como intersección de semiplanos contra una caja que cubre lo que hay: N es 1 ó 2 en
// la práctica y como mucho un puñado, así que no hay nada que optimizar.
static Polygons support_stump_cell(const std::vector<Vec2d> &centres, size_t i, const BoundingBox &bb)
{
    Polygons cell { bb.polygon() };
    if (centres.size() < 2)
        return cell;
    // Una cuerda más larga que la diagonal de la caja: el semiplano tiene que salirse de ella por
    // los cuatro lados para que el recorte no invente un borde que no existe.
    const double R = 2. * (Vec2d(double(bb.max.x() - bb.min.x()), double(bb.max.y() - bb.min.y())).norm() + 1.);
    for (size_t j = 0; j < centres.size() && ! cell.empty(); ++ j) {
        if (j == i)
            continue;
        Vec2d d = centres[i] - centres[j];
        const double dl = d.norm();
        if (dl < 1e-9)
            continue;   // dos tocones en el mismo sitio: no hay mediatriz que trazar
        d /= dl;
        const Vec2d m = 0.5 * (centres[i] + centres[j]);   // el punto medio, o sea la mediatriz
        const Vec2d v(- d.y(), d.x());                     // a lo largo de la mediatriz
        auto P = [](const Vec2d &p) { return Point(coord_t(std::lround(p.x())), coord_t(std::lround(p.y()))); };
        Polygon half({ P(m - R * v), P(m + R * v), P(m + R * v + 2. * R * d), P(m - R * v + 2. * R * d) });
        if (! half.is_counter_clockwise())
            half.reverse();
        cell = intersection(cell, Polygons{ half });
    }
    return cell;
}

// NEOTKO_SUPPORTZONES_TAG 24dic — UN PASO DEL TRONCO (zonas Choose), de una capa a la de debajo.
// docs/WIP/SUPPORT_ZONES_PALOS/01_ESTUDIO.md §2.
//
// Lo que había movía TODO el trozo con un solo centroide y sólo cerraba con lo que sobraba del
// presupuesto. Medido laminando: dos puntas a 16 mm con un pie en medio no se juntaban nunca (el
// centroide ya estaba encima del tocón) y una se moría de hambre a media altura; y con el pie a
// 30 mm una losa bajaba entera, 4,7 veces más material.
//
// 🔑 La regla ahora es por PUNTO, no por trozo: cada punto del contorno avanza hacia el tocón como
// mucho `d_max`, y se para al llegar a él. Con eso, sin casos especiales:
//   · cada isla viaja por su cuenta y se funden al encontrarse;
//   · una cara ancha se cierra MIENTRAS viaja;
//   · la capa de arriba siempre queda a `d_max` o menos de la de abajo: es la inclinación pedida.
//
// Dos garantías encima, que son las que hacen que el laminado sea bueno:
//   1. CUERPO: una isla fina engorda poco a poco hasta `body_r`. Una punta de pelo no baja como un
//      hilo, y no puede morirse de hambre.
//   2. NADA SE QUEDA SIN SUELO: si al moverse choca con la pieza (`solid`), el trozo de arriba
//      que se quedaría sin apoyo baja a plomo en vez de desaparecer.
static Polygons support_trunk_step(const Polygons &above, const Vec2d &stump_c, const Polygons &stump,
                                   const Polygons &solid, const Polygons &solid_gap, double d_max, double body_r)
{
    // 🚨 Dos contornos de la pieza, y no son intercambiables:
    //   · `solid`: la pieza tal cual. Es lo único que corta la columna.
    //   · `solid_gap`: con su separación. Es lo que se le quitará AL IMPRIMIR, y aquí sólo sirve para
    //     medir cuánta rama va a quedar de verdad. Cortar con éste borraba el soporte entero en una
    //     pared casi vertical, donde el contacto nace dentro de la propia separación.
    if (above.empty())
        return {};
    // El radio del tocón: dentro de él no hay a dónde ir.
    const double stump_r = std::sqrt(std::abs(area(stump)) / PI);
    const double seg_max = scaled<double>(1.);   // un lado largo se trocea: el movimiento no es lineal
    auto step_ring = [&](const Polygon &ring) {
        Polygon out;
        out.points.reserve(ring.points.size() * 2);
        for (size_t i = 0; i < ring.points.size(); ++ i) {
            const Vec2d  a = ring.points[i].cast<double>();
            const Vec2d  b = ring.points[(i + 1) % ring.points.size()].cast<double>();
            const int    n = std::max(1, int(std::ceil((b - a).norm() / seg_max)));
            for (int k = 0; k < n; ++ k) {
                const Vec2d  p  = a + (b - a) * (double(k) / double(n));
                const Vec2d  q  = p - stump_c;
                const double rr = q.norm();
                const Vec2d  m  = (rr <= stump_r) ? p : Vec2d(stump_c + q * (std::max(stump_r, rr - d_max) / rr));
                out.points.emplace_back(coord_t(std::lround(m.x())), coord_t(std::lround(m.y())));
            }
        }
        return out;
    };

    Polygons moved;
    for (const ExPolygon &isl : union_ex(above)) {
        polygons_append(moved, Polygons{ step_ring(isl.contour) });
        for (const Polygon &h : isl.holes) {
            Polygon hh = step_ring(h);
            if (hh.size() >= 3)
                moved.emplace_back(std::move(hh));
        }
    }
    moved = union_(moved);
    if (! solid.empty())
        moved = diff(moved, solid);
    auto printable = [&solid_gap](const Polygons &p) { return solid_gap.empty() ? p : diff(p, solid_gap); };
    // El CUERPO: lo que no llega a tenerlo engorda `d_max` por capa hacia donde haya sitio. Ser más
    // ancho que la capa de arriba nunca es un voladizo. 🔑 Se engorda DESPUÉS de recortar contra la
    // pieza y se vuelve a recortar: con un disco centrado, una astilla pegada a una pared perdía por
    // un lado lo que ganaba por el otro y la rama se cortaba a media altura.
    {
        const double body_area = PI * body_r * body_r;
        Polygons     grown;
        for (const ExPolygon &isl : union_ex(moved)) {
            const Polygons self = to_polygons(isl);
            const Polygons real = printable(self);
            if (std::abs(area(real)) < body_area || opening(real, float(0.5 * body_r)).empty())
                polygons_append(grown, offset(self, float(d_max)));
        }
        if (! grown.empty())
            moved = union_(moved, solid.empty() ? grown : diff(grown, solid));
    }
    // El pie se abre al ritmo de la inclinación en cuanto se pisa (s344c), nunca de golpe.
    if (! intersection(moved, stump).empty())
        moved = union_(moved, intersection(stump, offset(moved, float(d_max))));

    if (! solid.empty()) {
        moved = diff(moved, solid);   // el tocón puede apoyar pegado a la pieza
        const Polygons above_free = diff(above, solid);
        const float    reach      = float(d_max + scaled<double>(0.02));
        const float    half_w     = float(0.5 * body_r);
        // 1. Lo que arriba tiene grosor imprimible tiene que tener debajo, a `d_max` o menos, algo con
        //    grosor imprimible. Si no, ahí se baja a plomo y se vuelve a intentar en la capa siguiente.
        //    🔑 Se mira el GROSOR y no si hay algo debajo: contra una pared la pieza se come un poco por
        //    capa, y cada capa por separado parece apoyada hasta que ya no queda nada (con un muro en
        //    medio moría a 5 mm de la cama; detrás de un poste se deshacía en migas).
        Polygons lost = diff(opening(printable(above_free), half_w), offset(opening(printable(moved), half_w), reach));
        // Sólo junto a la pieza, que es la que se come el grosor. Al aire, una esquina que se cierra
        // también «pierde grosor» y es justo lo que se quiere: sin esto la columna no estrechaba.
        if (! lost.empty())
            lost = opening(intersection(lost, offset(solid_gap, float(body_r))), scaled<float>(0.05f));
        if (! lost.empty())
            moved = union_(moved, intersection(above_free, offset(lost, float(body_r))));
        // 2. Y lo fino, que aún no tiene grosor, al menos tiene que tener algo.
        Polygons orphan = opening(diff(above_free, offset(moved, reach)), scaled<float>(0.05f));
        if (! orphan.empty())
            moved = union_(moved, intersection(above_free, offset(orphan, float(body_r))));
    }
    for (Polygon &poly : moved)
        poly.douglas_peucker(scaled<double>(0.005));
    moved.erase(std::remove_if(moved.begin(), moved.end(), [](const Polygon &p) { return p.size() < 3; }), moved.end());
    return moved;
}

static std::vector<CorridorShift> support_corridor_pair_components(const Polygons &corridor_above, const Polygons &corridor_here)
{
    std::vector<CorridorShift> out;
    const ExPolygons comps_above = union_ex(corridor_above);
    const ExPolygons comps_here  = union_ex(corridor_here);
    if (comps_above.empty() || comps_here.empty())
        return out;

    std::vector<Vec2d> centroid_here(comps_here.size());
    for (size_t j = 0; j < comps_here.size(); ++ j)
        centroid_here[j] = support_corridor_centroid(to_polygons(comps_here[j]));

    out.reserve(comps_above.size());
    for (const ExPolygon &above : comps_above) {
        const Polygons above_polys = to_polygons(above);
        const Vec2d    c_above     = support_corridor_centroid(above_polys);
        size_t         best        = size_t(-1);
        double         best_score  = 0.;
        for (size_t j = 0; j < comps_here.size(); ++ j) {
            const double a = area(intersection(above_polys, to_polygons(comps_here[j])));
            if (a > best_score) {
                best_score = a;
                best       = j;
            }
        }
        if (best == size_t(-1)) {
            // Nothing below overlaps this island: fall back to the closest one.
            double best_dist = std::numeric_limits<double>::max();
            for (size_t j = 0; j < comps_here.size(); ++ j) {
                const double d = (centroid_here[j] - c_above).squaredNorm();
                if (d < best_dist) {
                    best_dist = d;
                    best      = j;
                }
            }
        }
        out.push_back({ above, centroid_here[best] - c_above });
    }
    return out;
}

SupportGeneratorLayersPtr PrintObjectSupportMaterial::bottom_contact_layers_and_layer_support_areas(
    const PrintObject &object, const SupportGeneratorLayersPtr &top_contacts, std::vector<Polygons> &buildplate_covered, 
    SupportGeneratorLayerStorage &layer_storage, std::vector<Polygons> &layer_support_areas) const
{
    if (top_contacts.empty())
        return SupportGeneratorLayersPtr();

#ifdef SLIC3R_DEBUG
    static size_t s_iRun = 0;
    size_t iRun = s_iRun ++;
#endif /* SLIC3R_DEBUG */

    //FIXME higher expansion_to_slice here? why?
    //const auto   expansion_to_slice = m_support_material_flow.scaled_spacing() / 2 + 25;
    const SupportGridParams grid_params(*m_object_config, m_support_params.support_material_flow);
    const bool buildplate_only = ! buildplate_covered.empty();

    // Allocate empty surface areas, one per object layer.
    layer_support_areas.assign(object.total_layer_count(), Polygons());

    // find object top surfaces
    // we'll use them to clip our support and detect where does it stick
    SupportGeneratorLayersPtr bottom_contacts;

    // There is some support to be built, if there are non-empty top surfaces detected.
    // Sum of unsupported contact areas above the current layer.print_z.
    Polygons  overhangs_projection;
    // Sum of unsupported enforcer contact areas above the current layer.print_z that belong to no
    // zone: the painted brush (project_and_append_custom_facets, SupportAnnotations) has no
    // ModelVolume behind it, so it has no corridor either and keeps descending vertically exactly
    // as it does today. That is the F5 path and F2 must not disturb it.
    Polygons  enforcers_projection;

    // NEOTKO_SUPPORTZONES_TAG s286 F2 — identity of zone (§6 F2).
    // The enforcer slices are requested ONCE and cached outside the loop: this re-slices, it is
    // not a getter.
    // ✅ They come indexed BY OBJECT LAYER (zs_from_layers(this->layers()), PrintObjectSlice.cpp),
    // which is exactly the index this loop walks: nothing to remap.
    // With no enforcers the function takes its early out and returns empty, so with zero zones
    // none of the blocks below run and the result stays byte-identical to today (§4.3).
    const std::vector<SupportZoneSlices> zones = object.slice_support_enforcers_per_zone();
    // One accumulator per zone (§6 F2). Two streams became N, which is what the plan called
    // "generalising a pattern that is already written".
    // NEOTKO_SUPPORTZONES_TAG s286b — LAS ZONAS QUE SE TOCAN Y SON IGUALES SE FUNDEN.
    //
    // 🚨 Medido en gcode por él, comparando el MISMO pilar contra sí mismo: con un vecino al lado
    // salía un −3% constante durante noventa capas y hasta −23% arriba, donde los dos bloques se
    // solapan de verdad. En el donut grande eran −33% al llegar a la cama. La causa no es el
    // corredor: es el reparto por prioridad de más abajo, que le quita a la zona de menos prioridad
    // la banda compartida — y como la proyección sólo se recorta y nunca se recupera, el mordisco
    // de arriba se arrastra hasta el suelo.
    //
    // 🔑 Ese reparto existe por una razón buena: que dos RECETAS distintas no se peleen por el
    // mismo material. Cuando las dos zonas llevan la misma receta no hay nada que repartir, y
    // repartir sólo produce una costura y una columna desnutrida. Su propia regla, dicha al revés:
    // si se tocan y son iguales, son la misma cosa.
    //
    // Criterio objetivo, no heurístico: misma config ⇒ misma familia. Las familias distintas se
    // siguen apartando entre sí exactamente como hasta ahora, que es para lo que se hizo.
    // 🚨 s299c — ESTA COMPARACIÓN SE ROMPIÓ SOLA EN s288, Y NADIE SE ENTERÓ.
    //
    // Era `a->config.get() == b->config.get()`: la config ENTERA. Funcionaba cuando una zona no
    // llevaba nada propio encima. Desde s288 cada zona guarda su gesto —un JSON distinto por zona
    // por construcción, porque lleva sus puntos dentro— así que dos zonas ya NO podían salir
    // iguales nunca. Resultado: todas las zonas caían en familias distintas, el reparto por
    // prioridad volvía a aplicarse siempre, y con él la costura y la columna desnutrida que s286b
    // había medido y arreglado. Es exactamente el hueco que el dueño ve entre dos soportes que se
    // tocan, y el "a veces" es simplemente si se tocan o no.
    //
    // 🔑 La familia es una pregunta sobre la RECETA — "¿se van a pelear por el material?" — así que
    // se compara la config ignorando lo que es del editor. El gesto es descriptivo; el ángulo y el
    // modo de siembra cambian por dónde baja cada columna, no con qué se imprime, y el corredor
    // sigue siendo de cada zona porque el reparto sólo toca el área IMPRESA, nunca el acumulador.
    static const std::set<std::string> zone_editor_keys {
        "neotko_support_zone_gesture", "neotko_zone_lean_deg", "neotko_zone_roof_only",
        "neotko_zone_solid", "neotko_zone_land_only", "neotko_zone_legs" };
    auto same_recipe = [](const ModelVolume *a, const ModelVolume *b) {
        if (a == nullptr || b == nullptr)
            return false;
        for (const t_config_option_key &k : a->config.get().diff(b->config.get()))
            if (zone_editor_keys.find(k) == zone_editor_keys.end())
                return false;
        return true;
    };
    std::vector<size_t> zone_family(zones.size(), 0);
    size_t              n_families = 0;
    for (size_t i = 0; i < zones.size(); ++ i) {
        bool found = false;
        for (size_t j = 0; j < i; ++ j) {
            if (same_recipe(zones[i].model_volume, zones[j].model_volume)) {
                zone_family[i] = zone_family[j];
                found = true;
                break;
            }
        }
        if (! found)
            zone_family[i] = n_families ++;
    }
    // NEOTKO_SUPPORTZONES_TAG s286c F4 — la tabla familia → materiales, y el almacén de áreas que
    // hace que la identidad sobreviva hasta el toolpath (Print.hpp, SupportFamilyAreas). Sin esto
    // el reparto de más abajo se pierde en el union_ y no hay forma de decidir quién extruye qué.
    PrintObject::SupportFamilyAreas family_areas;
    family_areas.families.resize(n_families);
    for (size_t i = 0; i < zones.size(); ++ i) {
        const ModelVolume *v = zones[i].model_volume;
        if (v == nullptr)
            continue;
        PrintObject::SupportFamily &f = family_areas.families[zone_family[i]];
        // 0 = "como el objeto", que es lo que Orca ya entiende por 0 en estas dos claves. Las zonas
        // de una misma familia comparten config por definición, así que leer la primera basta.
        if (v->config.has("support_filament"))
            f.body_filament = v->config.opt_int("support_filament");
        if (v->config.has("support_interface_filament"))
            f.interface_filament = v->config.opt_int("support_interface_filament");
    }
    family_areas.areas.assign(object.total_layer_count(), std::vector<Polygons>(n_families, Polygons()));
    family_areas.layer_print_z.reserve(object.layers().size());
    for (const Layer *l : object.layers())
        family_areas.layer_print_z.push_back(float(l->print_z));
    family_areas.layer_print_z.resize(family_areas.areas.size(), family_areas.layer_print_z.empty() ? 0.f : family_areas.layer_print_z.back());

    if (! zones.empty())
        CORRIDOR_LOG("[CORRIDOR] s286b familias de zona=" << n_families << " de " << zones.size()
            << " zonas (misma config = se funden en vez de repartirse)");

    std::vector<Polygons> zones_projection(zones.size(), Polygons());
    // 🔎 s299c-bis — contadores de la zona maciza, resumidos por zona al final del descenso.
    // NEOTKO_SUPPORTZONES_TAG s299d — la capa donde ACABA cada zona.
    //
    // 🔑 Hace falta para distinguir el aterrizaje que el usuario eligió de los apoyos que la
    // columna se encuentra por el camino. Ver `zone_lands_here` más abajo.
    std::vector<int>      zone_bottom_layer(zones.size(), -1);
    for (size_t zi = 0; zi < zones.size(); ++ zi)
        for (size_t i = 0; i < zones[zi].slices.size(); ++ i)
            if (! zones[zi].slices[i].empty()) {
                zone_bottom_layer[zi] = int(i);
                break;
            }
    // NEOTKO_SUPPORTZONES_TAG s301 — EL TOCÓN, Y CÓMO SE RECONOCE UN ÁRBOL DE BLOQUES.
    //
    // 🔑 El gesto acordado en s300 es «pintamos área, plantamos tocón, el resto crece solo»: la zona
    // deja de ser un pilar lofteado y pasa a ser una CABEZA arriba, unos TOCONES abajo, y NADA en
    // medio. Al rebanar eso sale como capas con bloque arriba, capas con bloque abajo, y un hueco.
    //
    // 🔑 Y por eso aquí no hace falta ninguna clave de config nueva: el modo se reconoce por la
    // GEOMETRÍA. Un bloque lofteado es contiguo por construcción —es un loft de cuatro anillos, no
    // puede tener una capa vacía en medio— así que jamás entra por esta puerta y su descenso sale
    // byte-idéntico al de hoy. Preguntarle al volumen por una clave sería inventar una segunda
    // verdad sobre algo que la propia malla ya contesta.
    //
    // ⚠️ El centroide del tocón se calcula con `support_corridor_centroid()`, el MISMO que usa el
    // descenso. La lección de s300 dicha en corto: dos consumidores calculando por su cuenta el
    // mismo dato geométrico se equivocan los dos.
    //
    // 🔑 `zone_stump_top` es la capa donde el corredor REAPARECE al bajar, o sea la tapa del tocón,
    // y no es un dato de adorno: es donde se mide el aviso de «esta raíz no da para todo». Medirlo
    // en la capa de abajo llegaría tarde — para entonces el recorte contra el tocón ya se habría
    // comido la isla que no llegaba, y el aviso no se dispararía nunca.
    struct ZoneStump { Polygons poly; Vec2d c { Vec2d::Zero() }; };
    std::vector<std::vector<ZoneStump>> zone_stumps(zones.size());
    std::vector<char>                   zone_guided(zones.size(), char(0));
    std::vector<int>                    zone_top_layer(zones.size(), -1);
    std::vector<int>                    zone_stump_top(zones.size(), -1);
    // NEOTKO_SUPPORTZONES_TAG 19dic — EL TRONCO (Choose). La capa más baja de la cabeza: por encima
    // todavía entran contactos nuevos y la columna sólo VIAJA; por debajo ya se puede cerrar.
    std::vector<int>                    zone_head_bot(zones.size(), -1);
    // NEOTKO_SUPPORTZONES_TAG s344f — LAS PATAS (Choose, `zones[zi].legs`). Una por tocón, cada una
    // con su PROPIO acarreo: si se guardaran unidas, al bajar se solaparían y el reparto por
    // cercanía las volvería a cortar por la mitad. Vacío hasta la primera capa guiada.
    std::vector<std::vector<Polygons>>  zone_legs(zones.size());
    for (size_t zi = 0; zi < zones.size(); ++ zi) {
        const std::vector<Polygons> &zs = zones[zi].slices;
        for (int i = int(zs.size()) - 1; i >= 0; -- i)
            if (! zs[i].empty()) {
                zone_top_layer[zi] = i;
                break;
            }
        if (zone_bottom_layer[zi] < 0 || zone_top_layer[zi] <= zone_bottom_layer[zi])
            continue;
        // La banda de abajo, de una pieza: desde la capa más baja con bloque hasta la primera vacía.
        int t = zone_bottom_layer[zi];
        while (t + 1 < int(zs.size()) && ! zs[t + 1].empty())
            ++ t;
        zone_stump_top[zi] = t;
        // Si esa banda llega hasta arriba no hay hueco, y sin hueco esto es el pilar lofteado de
        // siempre: no se toca nada.
        if (t >= zone_top_layer[zi])
            continue;
        zone_guided[zi] = char(1);
        for (int i = t + 1; i < int(zs.size()); ++ i)
            if (! zs[i].empty()) { zone_head_bot[zi] = i; break; }
        for (const ExPolygon &isl : union_ex(zs[zone_bottom_layer[zi]])) {
            ZoneStump st;
            st.poly = to_polygons(isl);
            st.c    = support_corridor_centroid(st.poly);
            zone_stumps[zi].emplace_back(std::move(st));
        }
    }
    // NEOTKO_SUPPORTZONES_TAG s304 — EL LISTÓN CONTRA EL QUE SE MIDE UNA COLUMNA DESBOCADA.
    //
    // 🔑 En s303 el descenso guiado llegó a 723.092 mm2 —un cuadrado de 850 mm de lado— y el
    // log no dijo ni una palabra: los tres detectores de esta función miran hacia abajo (columna
    // que adelgaza, columna vaciada, zona comida por otra) y ninguno mira hacia arriba. Un cero
    // que no puede subir no es una verificación.
    //
    // El listón honrado es la propia zona: una columna guiada no tiene por qué ser más ancha que
    // la sección más gorda que el usuario dibujó. El factor deja sitio a la dilatación legítima
    // (la celda de la rejilla, el halo del regularizador) y no deja sitio a una plancha.
    std::vector<double> zone_max_slice_area(zones.size(), 0.);
    for (size_t zi = 0; zi < zones.size(); ++ zi)
        for (const Polygons &p : zones[zi].slices)
            zone_max_slice_area[zi] = std::max(zone_max_slice_area[zi], area(p));
    std::vector<char>   zone_blown(zones.size(), char(0));
    // NEOTKO_SUPPORTZONES_TAG s304 — cuanto le quita el techo de abajo a la rejilla, por zona.
    // Resumido al final del descenso y no por capa: 300 lineas iguales son el ruido que hace
    // inutil un log, y lo que se quiere saber es si el mordisco es constante (rejilla, sano) o
    // creciente (algo sigue desbocado).
    std::vector<double> grid_bite_total(zones.size(), 0.);
    std::vector<double> grid_bite_max(zones.size(), 0.);
    std::vector<size_t> grid_bite_layers(zones.size(), 0);
    std::vector<double>   solid_asked(zones.size(), 0.);
    std::vector<double>   solid_added(zones.size(), 0.);
    std::vector<size_t>   solid_layers(zones.size(), 0);
    // NEOTKO_SUPPORTZONES_TAG s300g — LA SECCIÓN SE APORTA EN EL TECHO, NI EN TODAS LAS CAPAS NI EN NINGUNA.
    //
    // 🔑 Medido en s300f con `print the whole block` APAGADO: la suma de TODOS los contactos de
    // techo de la zona daba 105.11 mm2 y la columna en la cama daba 115.21 mm2. Los dos números son
    // el mismo número. O sea que a la columna no la alimentaba nada más que el borde del techo, y
    // ese borde es una BANDA — `diff(slices[i], slices[i+1])` ensanchado media extrusión en
    // `SupportAnnotations`. Treinta y una bandas apiladas son un cascarón, y en las 273 líneas del
    // descenso `crece=0` sin una sola excepción: una banda que nace banda llega banda a la cama.
    //
    // 🔑 La distinción que faltaba: la banda es el CONTACTO correcto (por eso al apagar «maciza»
    // desaparecieron los techos dentro del muro) y la SEMILLA DE COLUMNA equivocada. Una columna
    // necesita la sección, no el perímetro. Eran dos consumidores comiendo del mismo polígono.
    //
    // Así que la sección del bloque entra donde el bloque TIENE techo, que son unas pocas capas, y
    // de ahí para abajo la columna desciende llena por el camino de siempre. Por las capas en las
    // que el bloque sólo atraviesa la pieza no aporta nada — que es justo lo que se ganó al apagar
    // «maciza» y no se quiere perder.
    //
    // ⚠️ Sólo para zonas con `neotko_zone_roof_only`. Con la opción apagada el enforcer clásico se
    // queda exactamente como estaba, y `solid` también: esto no reemplaza a ninguno de los dos, es
    // el punto medio que no existía.
    //
    // 🚨 `ModelConfig` no tiene `opt_bool()`. La opción se lee por su tipo, como en
    // `SupportAnnotations`; con `opt_int` compilaría y devolvería basura.
    //
    // 🚨 s300g — Y EL TECHO NO SE RECALCULA AQUÍ. En s300f lo calculé en este punto con
    // `diff(slices[i], slices[i+1])` y salieron las 300 capas: en un bloque inclinado ese diff
    // nunca es vacío. Ahora se lee `roof_layer`, que viene del rebanado y sí compensa la
    // inclinación. Es el MISMO vector que usa el contacto, que era el problema de fondo: dos
    // consumidores calculando por su cuenta lo mismo, y los dos mal.
    std::vector<char> zone_roof_only(zones.size(), char(0));
    for (size_t zi = 0; zi < zones.size(); ++ zi) {
        if (zones[zi].model_volume == nullptr)
            continue;
        const auto *ro = dynamic_cast<const ConfigOptionBool *>(
            zones[zi].model_volume->config.option("neotko_zone_roof_only"));
        if (ro != nullptr && ro->value)
            zone_roof_only[zi] = char(1);
    }
    // NEOTKO_SUPPORTZONES_TAG s344e — P1 DE LA AUDITORÍA (docs/WIP/SUPPORT_ZONES_AUDITORIA_27NOV.md §1).
    // 🔑 `roof_only` hacía DOS cosas: (a) sembrar la sección del bloque en sus capas de techo, y (b)
    // cambiar el contacto clásico por «sólo en el techo» (`SupportAnnotations`). En s301b se apagó
    // la clave entera por culpa de (b) —techos dentro del muro— y con ella se fue (a), que era lo
    // que hacía que la zona imprimiera LO DIBUJADO y no sólo el contacto. Toda zona hecha por el
    // gizmo (lleva gesto) recupera (a); (b) sigue apagada. La siembra resta `lslices + gap_xy`
    // más abajo, así que no puede entrar en la pieza.
    std::vector<char> zone_gizmo(zones.size(), char(0));
    for (size_t zi = 0; zi < zones.size(); ++ zi)
        if (zones[zi].model_volume != nullptr
            && (zones[zi].model_volume->config.has("neotko_support_zone_gesture")
                || zones[zi].model_volume->config.has("neotko_zone_lean_deg")))   // desbloqueada: sin gesto, con ángulo
            zone_gizmo[zi] = char(1);
    auto zone_seeds_section = [&zones, &zone_roof_only, &zone_gizmo](size_t zi, size_t layer_id) -> bool {
        if (layer_id >= zones[zi].slices.size() || zones[zi].slices[layer_id].empty())
            return false;
        // 19dic — en el TRONCO (Choose) no se siembra la sección dibujada: la cabeza la hacen los
        // contactos reales, y sembrarla era la «T» que luego no casaba con el árbol.
        if (zones[zi].legs)
            return false;
        return zones[zi].solid
            || ((zone_roof_only[zi] != 0 || zone_gizmo[zi] != 0) && layer_id < zones[zi].roof_layer.size()
                && zones[zi].roof_layer[layer_id] != 0);
    };
    // NEOTKO_SUPPORTZONES_TAG s299 — EL FRENO SE INVIERTE, y con él se cae el §3 del plan.
    //
    // Aquí había un escalar: `d_max = k · ancho`, uno para todas las capas y todas las zonas. El
    // ángulo era entonces la CONSECUENCIA (`atan(d_max / dz)`), y por eso con altura de capa
    // variable la misma zona se inclinaba distinto en cada tramo sin que nadie lo pidiera: 42° en
    // las capas gordas y casi 58° en las finas. Medido por el dueño con capa 0.32.
    //
    // 🔑 Ahora el ángulo es el DATO DE ENTRADA, uno por zona (`SupportZoneSlices::lean_deg`), y lo
    // que se recalcula por capa es cuánto puede desplazarse: `dz · tan(θ)`. La pared del pilar sale
    // recta a los grados pedidos, que es lo único que el usuario puede juzgar mirándola.
    //
    // 🚨 `dz` es la diferencia REAL de `print_z` con la capa de arriba, nunca `layer_height` (§8).
    // Se calcula dentro del bucle, que es donde las dos capas están a mano.
    //
    // `k` no desaparece: sigue siendo el tope físico de cordura que el editor dibuja como
    // recomendación (SupportZoneProbe.hpp). Aquí ya no impone nada.
    const double          corridor_k_advice = SUPPORT_CORRIDOR_K * m_support_params.support_material_flow.width();
    // 🚨 s286b — el guard de abajo sólo saltaba con la columna vaciada DE GOLPE en una capa, y una
    // columna no muere así: muere de hambre, un poco más estrecha en cada capa, hasta que
    // remove_sticks() se come lo que queda (T7) y lo de arriba se queda flotando. Ése fue
    // literalmente el "el soporte nace en el aire", y los logs decían `← ERROR = 0` mientras
    // pasaba. Un cero que no puede subir no es una verificación.
    //
    // Dos extrusiones de lado: por debajo de eso no hay columna que imprimir, la haya o no en el
    // papel. Es el mismo número con el que el editor avisa de "too narrow to print".
    const double          corridor_min_area = std::pow(scaled<double>(2. * m_support_params.support_material_flow.width()), 2.);
    // s301b — el MISMO número dicho como radio, que es lo que necesita el cono del tramo guiado:
    // erosionar media anchura por lado deja exactamente dos extrusiones.
    const double          corridor_min_half_w = scaled<double>(m_support_params.support_material_flow.width());
    if (! zones.empty()) {
        CORRIDOR_LOG("[CORRIDOR] s286 F2 | capas_objeto=" << int(object.total_layer_count())
            << " zonas=" << zones.size()
            << " k=" << SUPPORT_CORRIDOR_K
            << " line_width=" << m_support_params.support_material_flow.width() << "mm"
            << " paso_recomendado_por_k=" << corridor_k_advice << "mm"
            << " buildplate_only=" << int(buildplate_only));
        for (size_t zi = 0; zi < zones.size(); ++ zi) {
            const SupportZoneSlices &z = zones[zi];
            size_t n_layers = 0;
            for (const Polygons &p : z.slices)
                if (! p.empty())
                    ++ n_layers;
            CORRIDOR_LOG("[CORRIDOR]   zona prioridad=" << z.priority
                << " nombre=\"" << (z.model_volume ? z.model_volume->name : std::string("?")) << "\""
                << " angulo=" << z.lean_deg << "°"
                << " capas_con_bloque=" << n_layers
                << " capas=[" << zone_bottom_layer[zi] << ".." << zone_top_layer[zi] << "]"
                << (zone_guided[zi] != 0
                        ? std::string("  ← ÁRBOL DE BLOQUES: tocón hasta la capa ")
                          + std::to_string(zone_stump_top[zi]) + ", cabeza desde arriba, el medio crece"
                        : std::string()));
            // s301 — los tocones de esta zona, uno por línea. Es lo primero que se mira cuando la
            // columna no llega: si aquí sale un tocón donde no lo plantaste, el fallo está en el
            // editor y no en el descenso.
            for (size_t si = 0; si < zone_stumps[zi].size(); ++ si)
                CORRIDOR_LOG("[CORRIDOR]     tocón " << si
                    << " centro=(" << unscaled<double>(zone_stumps[zi][si].c.x())
                    << "," << unscaled<double>(zone_stumps[zi][si].c.y()) << ")mm"
                    << " area=" << unscale<double>(unscale<double>(area(zone_stumps[zi][si].poly))) << "mm2");
        }
        // T6: with smsGrid the support grid re-aligns itself to the bbox of each layer, so a
        // sliding column comes out in cell-sized jumps instead of sliding. Not gated in code —
        // gating a feature behind a flag is how you end up with a loop nobody enters — but said
        // out loud, because a jumpy corridor read as a corridor bug would cost a session.
        if (grid_params.style != smsSnug)
            CORRIDOR_LOG("[CORRIDOR] ⚠️ support_style no es Snug (T6): la rejilla se re-alinea por capa"
                " y el corredor saldra a saltos de celda, no deslizando.");
    }

    // Last top contact layer visited when collecting the projection of contact areas.
    int       contact_idx = int(top_contacts.size()) - 1;
    // 24dic — la pieza en la capa actual, sin y con su separación, una vez para todas las zonas.
    Polygons  trunk_solid, trunk_solid_gap;
    int       trunk_solid_layer = -1;
    for (int layer_id = int(object.total_layer_count()) - 2; layer_id >= 0; -- layer_id) {
        BOOST_LOG_TRIVIAL(trace) << "Support generator - bottom_contact_layers - layer " << layer_id;
        const Layer &layer = *object.get_layer(layer_id);
        // NEOTKO_SUPPORTZONES_TAG s284 F0 — §4.2: descending from layer_id+1 to layer_id, shift the
        // accumulated projection along the corridor's local axis.
        //
        // 🚨 This runs BEFORE merging this layer's new contacts: what gets translated is what came
        // from above, not what joins here, which is already at this level.
        //
        // ⚠️ The final intersection is the SAFETY NET, not the engine (§4.2). Clipping without
        // translating would empty the column as soon as the block leans; dilating and clipping
        // would instead fatten it until it fills the whole corridor.
        // NEOTKO_SUPPORTZONES_TAG s286 F2 — one corridor per zone, each guiding only its own
        // accumulator. What F0 did to the two global streams now happens N times, and the general
        // stream is NOT touched at all: after T1 (below) it carries automatic overhangs only, and
        // those keep falling straight down, which is §4.3's promise.
        for (size_t zi = 0; zi < zones.size(); ++ zi) {
            Polygons &projection = zones_projection[zi];
            if (projection.empty())
                continue;
            // NEOTKO_SUPPORTZONES_TAG s304 — EL DETECTOR QUE MIRA HACIA ARRIBA.
            //
            // 🚨 Va AQUÍ y no dentro de una rama a propósito: éste es el único punto por el que
            // pasan las tres (islas, bifurcada y guiada por tocón), y además ve el acumulador tal
            // como lo devolvió `project_support_to_grid()`, o sea con la cuantización de la rejilla
            // ya aplicada. Puesto dentro de una rama sólo vigilaría el camino que hoy sabemos roto.
            //
            // Una línea por zona y por slice, no por capa: la primera vez que se dispara ya lo ha
            // dicho todo, y 300 líneas iguales son exactamente el ruido que hace inútil un log.
            if (zone_blown[zi] == 0 && zone_max_slice_area[zi] > 0.
                && area(projection) > 4. * zone_max_slice_area[zi]) {
                zone_blown[zi] = char(1);
                CORRIDOR_LOG("[CORRIDOR] layer=" << layer_id << " z=" << layer.print_z
                    << " zona=" << zones[zi].priority
                    << " acumulador=" << unscale<double>(unscale<double>(area(projection)))
                    << " mm2 contra seccion_max_dibujada="
                    << unscale<double>(unscale<double>(zone_max_slice_area[zi])) << " mm2"
                    << "  ← ERROR the column is wider than anything the user drew"
                       " (runaway descent: check support_style and the d_max cap)");
            }
            const std::vector<Polygons> &zslices = zones[zi].slices;
            if (size_t(layer_id) + 1 >= zslices.size())
                continue;
            const Polygons &corridor_here  = zslices[layer_id];
            const Polygons &corridor_above = zslices[layer_id + 1];
            // NEOTKO_SUPPORTZONES_TAG s299 — el tope de ESTA capa y de ESTA zona.
            //
            // 🚨 El `dz` real del paso que se está dando, no `layer_height` (§8). Bajo ALH cambia en
            // cada capa y es justo lo que hace que un tope constante mienta.
            const double dz_mm = double(object.get_layer(layer_id + 1)->print_z) - double(layer.print_z);
            const double corridor_d_max = scaled<double>(
                SupportZones::corridor_d_max_mm(dz_mm, zones[zi].lean_deg));
            // NEOTKO_SUPPORTZONES_TAG 19dic — EL TRONCO: UNA SOLA REGLA DE ARRIBA ABAJO (Choose).
            // 🔑 Idea suya tras ver «mini cabezas que colapsan en una base y un árbol que no conecta»:
            // en una zona Choose, desde el primer contacto hasta la tapa del tocón, la columna NO se
            // recorta contra lo dibujado. Cada capa es la de arriba movida hacia el tocón (y cerrada
            // con lo que sobre del presupuesto, sólo por debajo de la cabeza) más los contactos nuevos
            // que entran a esta altura. Las puntas se juntan solas al bajar; no hay base ni escalón.
            const bool trunk_here = zones[zi].legs && zone_guided[zi] != 0 && ! zone_stumps[zi].empty()
                                 && layer_id > zone_stump_top[zi];
            if (corridor_here.empty() || trunk_here) {
                // NEOTKO_SUPPORTZONES_TAG s301 — AQUÍ ES DONDE EL TOCÓN TOMA EL MANDO.
                //
                // 🔑 Éste es el tramo intermedio del gesto de s300: el usuario pintó el área arriba
                // y plantó el tocón abajo, y en medio no dibujó nada. Hasta hoy esta rama bajaba a
                // plomo («Straighten»), que era lo correcto cuando lo único que podía acabarse era
                // un pilar lofteado. Con la cabeza y el tocón separados, bajar recto es
                // precisamente no ir a ninguna parte.
                //
                // 🔑 Y el cambio es de UNA LÍNEA de concepto: la dirección deja de salir de la forma
                // del bloque y sale del tocón. Todo lo demás —el tope `d_max` recalculado con el
                // `dz` real, el recorte contra el objeto, el emparejamiento— ya estaba escrito y no
                // se toca. Ahí está lo barato de esta feature.
                //
                // ⚠️ Las tres guardas de abajo importan las tres:
                //   · sin hueco no es un árbol de bloques, es un pilar que se acabó ⇒ Straighten;
                //   · sin tocones no hay imán al que ir;
                //   · y POR DEBAJO del tocón el imán ya quedó atrás. Sin esa tercera, una columna
                //     que sigue bajando tras pasar el tocón se pondría a perseguir hacia arriba un
                //     centroide que ya dejó, o sea a desviarse sin motivo hasta la cama.
                if (zone_guided[zi] == 0 || zone_stumps[zi].empty() || layer_id <= zone_bottom_layer[zi]) {
                    // §4.2-bis, `Straighten` (the proposed default): the block ended, the column stops
                    // being guided and keeps descending vertically from wherever it was.
                    CORRIDOR_LOG("[CORRIDOR] layer=" << layer_id << " z=" << layer.print_z
                        << " zona=" << zones[zi].priority
                        << " corridor EXHAUSTED -> Straighten (keeps descending vertically)");
                    continue;
                }

                // s344e — aquí estuvo «HEREDA LA SECCIÓN DIBUJADA» (27-nov). Lo sustituye la siembra
                // en el techo de `zone_seeds_section` (P1), que además resta el objeto con su hueco.
                // El reparto: cada tocón se lleva los puntos que le caen más cerca (su celda de
                // Voronoi), y ESE trozo es el que se mueve hacia él. El porqué de repartir el plano
                // en vez de la lista de islas está con `support_stump_cell()`: el interior del
                // centro de un toro es UN anillo, y por islas se iría entero hacia un lado.
                const double area_before_g = area(projection);
                std::vector<Vec2d> centres;
                centres.reserve(zone_stumps[zi].size());
                for (const ZoneStump &st : zone_stumps[zi])
                    centres.push_back(st.c);
                BoundingBox bb = get_extents(projection);
                for (const Vec2d &c : centres)
                    bb.merge(Point(coord_t(std::lround(c.x())), coord_t(std::lround(c.y()))));
                bb.offset(scaled<coord_t>(10.));

                Polygons moved;
                double   v_max      = 0.;
                double   shrink_max = 0.;
                size_t   n_clamped  = 0;
                size_t   n_parts    = 0;
                for (size_t si = 0; si < centres.size(); ++ si) {
                    // s344f — en modo patas, la primera capa guiada COPIA la columna para cada
                    // tocón (el trípode que él pidió: «patas que crecen hasta el cambio de
                    // ángulo»), y a partir de ahí cada pata baja con lo suyo. Sin patas, el reparto
                    // de siempre: cada tocón se lleva lo que le cae más cerca.
                    const bool legs = zones[zi].legs && centres.size() > 1
                                   && (! trunk_here || layer_id < zone_head_bot[zi]);   // 19dic: dentro de la cabeza entran contactos
                    if (legs && zone_legs[zi].size() != centres.size())
                        zone_legs[zi].assign(centres.size(), projection);
                    Polygons part = legs ? zone_legs[zi][si]
                        : (centres.size() == 1)
                        ? projection
                        : intersection(projection, support_stump_cell(centres, si, bb));
                    if (part.empty())
                        continue;
                    ++ n_parts;
                    // NEOTKO_SUPPORTZONES_TAG 24dic — el tronco de Choose baja punto a punto
                    // (`support_trunk_step`). Las zonas viejas sin patas siguen por lo de abajo,
                    // para que lo ya guardado con Whole patch, Round o Paint salga igual que siempre.
                    if (zones[zi].legs) {
                        if (trunk_solid_layer != layer_id) {
                            trunk_solid          = to_polygons(layer.lslices);
                            trunk_solid_gap      = offset(layer.lslices, float(scale_(m_support_params.gap_xy)));
                            trunk_solid_layer = layer_id;
                        }
                        const Polygons &stump  = zone_stumps[zi][si].poly;
                        const double    r_foot = std::sqrt(std::abs(area(stump)) / PI);
                        const double    body_r = std::min(r_foot, scaled<double>(TRUNK_BODY_LINES * m_support_params.support_material_flow.width()));
                        part = support_trunk_step(part, centres[si], stump, trunk_solid, trunk_solid_gap, corridor_d_max, body_r);
                        if (legs)
                            zone_legs[zi][si] = part;
                        polygons_append(moved, std::move(part));
                        continue;
                    }
                    // 🚨 El desplazamiento se mide desde el centroide del TROZO, no del acumulador
                    // entero: es la mitad que va a este tocón, y preguntarle al conjunto sería el
                    // mismo error que el §4.2 documenta para el corredor bifurcado.
                    const Vec2d  c     = support_corridor_centroid(part);
                    Vec2d        v     = centres[si] - c;
                    const double v_raw = v.norm();
                    v_max = std::max(v_max, v_raw);
                    if (v_raw > corridor_d_max) {
                        v *= corridor_d_max / v_raw;
                        ++ n_clamped;
                    }
                    const Point t(coord_t(std::lround(v.x())), coord_t(std::lround(v.y())));
                    if (t != Point(0, 0))
                        for (Polygon &poly : part)
                            poly.translate(t);

                    // NEOTKO_SUPPORTZONES_TAG s301b — Y AQUÍ SE CONTRAE, QUE ES LA MITAD QUE FALTABA.
                    //
                    // 🚨 Medido en el primer build: la columna llegaba encima del tocón en la capa
                    // 114 y seguía bajando 114 capas más con sus 385.5 mm2 intactos, hasta que el
                    // tocón la recortaba de golpe en la capa 5. En pantalla eso es una PLANCHA con
                    // un pie debajo, no un tronco. El §8 pedía las dos cosas —«se contrae Y se
                    // dirige hacia el tocón»— y sólo estaba la segunda: el tocón era un imán para
                    // la POSICIÓN y no para el TAMAÑO.
                    //
                    // 🔑 El presupuesto es el MISMO `d_max`, y se reparte, no se duplica. Un punto
                    // del contorno que se traslada `|v|` y además se mete `s` recorre `|v| + s`, así
                    // que dejar los dos a `d_max` permitiría el doble de inclinación de la pedida
                    // por un lado. Primero se gasta en llegar y lo que sobre en cerrar: mientras la
                    // columna viaja apenas se estrecha, y en cuanto está encima del tocón dedica el
                    // presupuesto entero a bajar en cono al ángulo que el usuario eligió.
                    //
                    // Y se para en dos sitios, los dos justificados abajo: en el propio tocón
                    // cuando lo alcanza, y en dos extrusiones de ancho cuando no puede alcanzarlo.
                    const double d_shrink = (trunk_here && layer_id >= zone_head_bot[zi]) ? 0.   // 19dic: en la cabeza no se cierra
                                          : corridor_d_max - std::min(v_raw, corridor_d_max);
                    if (d_shrink > SCALED_EPSILON) {
                        const Polygons &stump = zone_stumps[zi][si].poly;
                        Polygons        s     = offset(part, - float(d_shrink));
                        // 🔑 EL FRENO ES EL PROPIO TOCÓN, y es lo que hace que el cono se pare
                        // exactamente donde tiene que pararse. En cuanto la columna pisa su pie se
                        // le devuelve el pie entero en cada capa: erosiona todo menos eso, así que
                        // converge a la forma del tocón y ahí se queda. Sin esta línea el cono no
                        // sabría cuándo ha llegado.
                        //
                        // ⛔ Y sólo cuando YA lo pisa. Unir el tocón antes sería hacer aparecer un
                        // trozo de columna en el aire, a un lado y sin nada encima.
                        // NEOTKO_SUPPORTZONES_TAG s344c — Y SE ABRE AL RITMO DE LA INCLINACIÓN.
                        // 🔑 Antes se le daba el tocón ENTERO en la primera capa que lo pisaba: la
                        // rama pasaba de su ancho al del tocón de golpe (el «corte muy seco» del
                        // 27-nov). Ahora dentro del tocón crece `d_max` por capa, el mismo
                        // presupuesto que la inclinación: un pie acampanado a ese ángulo, tipo
                        // árbol, que converge igual al tocón y ahí se queda.
                        if (! intersection(part, stump).empty())
                            s = union_(s, intersection(stump, offset(part, float(corridor_d_max))));
                        // Y nunca por debajo de dos extrusiones de ancho: un área que no puede
                        // converger en un tocón —un anillo alrededor de un agujero, por ejemplo—
                        // se estrecharía si no hasta desaparecer, que es la muerte por hambre de
                        // T7. Cuando esto frena, el aviso de «esta raíz no da para todo» de más
                        // abajo es el que dice qué hacer: plantar otro tocón.
                        if (! s.empty() && ! offset(s, - float(corridor_min_half_w)).empty()) {
                            part = std::move(s);
                            shrink_max = std::max(shrink_max, d_shrink);
                        }
                    }
                    if (legs)
                        zone_legs[zi][si] = part;
                    polygons_append(moved, std::move(part));
                }
                // ⚠️ NO hay `intersection` en este tramo, a diferencia de las dos ramas de abajo:
                // aqui no existe corredor contra el que recortar.
                //
                // 🚨 s304, PRIMER BUILD FALLIDO, y la leccion vale mas que el codigo que no puso:
                // aqui puse un techo `intersection(moved, expand(projection, d_max))` creyendo que
                // acotaba el descenso desbocado. Salio `techo_corto=0.0000` en las 601 lineas del
                // log, y tenia que salir: `moved` es `projection` trasladado como mucho `d_max`, o
                // sea que ya estaba dentro de ese `expand` POR CONSTRUCCION. Un clamp sobre el lado
                // que no crece. El dato que lo decia estaba delante desde el principio:
                // `area_post` de la capa 308 es 255,73 y `area_pre` de la 307 es 341,37, asi que
                // los +86 mm2 aparecen ENTRE capas, no dentro de la rama. Donde muerde de verdad
                // esta en `project_support_to_grid()`, al pie de este mismo bucle.
                projection = moved.empty() ? Polygons() : union_(moved);
                const double area_after_g = area(projection);
                CORRIDOR_LOG("[CORRIDOR] layer=" << layer_id << " z=" << layer.print_z
                    << " zona=" << zones[zi].priority << " GUIADO POR TOCÓN"
                    << " trozos=" << n_parts << " tocones=" << zone_stumps[zi].size()
                    << " |v|_pedido_max=" << unscaled<double>(v_max) << "mm"
                    << " contraido=" << unscaled<double>(shrink_max) << "mm"
                    << " clamped=" << n_clamped
                    << " angulo=" << zones[zi].lean_deg << "° dz=" << dz_mm
                    << "mm d_max=" << unscaled<double>(corridor_d_max) << "mm"
                    << " area_pre=" << unscale<double>(unscale<double>(area_before_g))
                    << " area_post=" << unscale<double>(unscale<double>(area_after_g)) << " mm2"
                    // Misma escalera de desnutrición que las otras dos ramas: una columna se muere
                    // igual de callada aquí que allí, y un tramo guiado sin este detector sería el
                    // único sitio del descenso donde no se vería.
                    << ((area_before_g > 0. && area_after_g <= 0.) ? "  ← ERROR column emptied on the guided run"
                        : (area_before_g > corridor_min_area && area_after_g <= corridor_min_area)
                            ? "  ← ERROR column starved below two extrusions (it will be removed and leave the support above floating)"
                        : (area_before_g > 0. && area_after_g < 0.75 * area_before_g)
                            ? "  ← WARN column lost more than a quarter in one layer"
                            : ""));
                continue;
            }
            // NEOTKO_SUPPORTZONES_TAG s301 — EL AVISO HONESTO: «esta raíz no da para todo».
            //
            // 🔑 Se mide EN LA TAPA DEL TOCÓN —la capa donde el corredor reaparece— y no antes ni
            // después, y las dos cosas importan:
            //   · antes no se sabe: una isla que parece lejísimos a media altura llega de sobra si
            //     le quedan doscientas capas de presupuesto;
            //   · después es tarde: una capa más abajo el `intersection` contra el tocón ya se
            //     habrá comido la isla que no llegaba, y el aviso no se dispararía nunca. Éste es
            //     el mismo error que costó s300f — medir un dato después de que otro lo pise.
            //
            // Y es la mitad honrada del gesto: con un solo tocón bajo un área grande el usuario
            // tiene que enterarse de que el otro lado no llega, con su capa y su isla, en vez de
            // descubrirlo en la cama impresa.
            if (zone_guided[zi] != 0 && layer_id == zone_stump_top[zi] && ! zone_stumps[zi].empty()) {
                Polygons all_stumps;
                for (const ZoneStump &st : zone_stumps[zi])
                    polygons_append(all_stumps, st.poly);
                size_t   n_unreached = 0;
                for (const ExPolygon &isl : union_ex(projection)) {
                    const Polygons part = to_polygons(isl);
                    if (! intersection(part, all_stumps).empty())
                        continue;
                    ++ n_unreached;
                    const Vec2d c = support_corridor_centroid(part);
                    double d_min = std::numeric_limits<double>::max();
                    for (const ZoneStump &st : zone_stumps[zi])
                        d_min = std::min(d_min, (st.c - c).norm());
                    CORRIDOR_LOG("[CORRIDOR] layer=" << layer_id << " z=" << layer.print_z
                        << " zona=" << zones[zi].priority
                        << " isla en (" << unscaled<double>(c.x()) << "," << unscaled<double>(c.y()) << ")mm"
                        << " area=" << unscale<double>(unscale<double>(area(part))) << "mm2"
                        << " se queda a " << unscaled<double>(d_min) << "mm del tocón más cercano");
                }
                if (n_unreached > 0)
                    CORRIDOR_LOG("[CORRIDOR] layer=" << layer_id << " zona=" << zones[zi].priority
                        << "  🚨 esta raíz no da para todo: " << n_unreached
                        << " isla(s) no alcanzan ningún tocón con " << zone_stumps[zi].size()
                        << " plantado(s) — planta otro tocón bajo esa zona, o sube el ángulo");
                // NEOTKO_SUPPORTZONES_TAG s343 — LO QUE NO CABE EN LOS TOCONES, BAJA A PLOMO.
                //
                // 🚨 Medido en la tabla de surf (dos slices del dueño). Primero fueron 19 islas de la
                // cola que no llegaban a ningún tocón. Al arreglar sólo ésas, seguía fallando: en la
                // capa de abajo `fuera_sin_v=53.97 mm2` de 57.95. La columna SÍ tocaba sus tocones,
                // pero llegaba ancha: el tramo guiado eran 2 capas (hueco de 1 mm a 45°), sin tiempo
                // para contraerse, y el recorte contra la banda de tocones se comía todo lo que
                // sobresalía de ellos. En la cama: el soporte acababa a 2.6 mm, flotando.
                //
                // 🔑 Así que la regla es de área, no de isla: en la tapa del tocón, TODO lo que queda
                // fuera de los tocones pasa al flujo GENERAL (`overhangs_projection`), el de los
                // voladizos automáticos, que baja recto y que el motor ya recorta contra la pieza
                // capa a capa. Lo que sí cae sobre un tocón sigue por el tocón. El aviso de arriba
                // sigue diciendo qué islas no llegaron.
                {
                    const Polygons overflow = diff(projection, all_stumps);
                    if (! overflow.empty()) {
                        const double overflow_area = area(overflow);
                        projection = intersection(projection, all_stumps);
                        // Con «sólo sobre la cama» la base del soporte sale de `enforcers_projection`
                        // (ver `base` más abajo), así que ahí también, o se perdería igual.
                        if (buildplate_only)
                            polygons_append(enforcers_projection, overflow);
                        polygons_append(overhangs_projection, overflow);
                        CORRIDOR_LOG("[CORRIDOR] layer=" << layer_id << " zona=" << zones[zi].priority
                            << " s343 fuera_de_tocones=" << unscale<double>(unscale<double>(overflow_area)) << "mm2"
                            << " (islas_sin_tocon=" << n_unreached << ")"
                            << " -> bajan a plomo por el flujo general (soporte normal hasta la cama)");
                    }
                }
            }
            // NEOTKO_SUPPORTZONES_TAG s343g — Y POR DEBAJO DE LA TAPA, LO MISMO, CAPA A CAPA.
            //
            // 🚨 Medido en el tercer slice de la tabla: la tapa (capa 12) bajó a plomo 134 mm², pero
            // en la capa 11 se perdieron otros 43 (`fuera_sin_v=43.41`). Es contacto NUEVO que el
            // pie siembra justo ahí, expandido por la rejilla un poco más allá de la banda de
            // tocones; el recorte de la capa siguiente se lo comía y quedaba un soporte colgando a
            // un par de milímetros de la cama. Así que en toda la banda de tocones, lo que sobresale
            // de su sección pasa al flujo general antes del recorte, igual que en la tapa.
            if (zone_guided[zi] != 0 && layer_id < zone_stump_top[zi] && ! corridor_here.empty()) {
                const Polygons overflow = diff(projection, corridor_here);
                if (! overflow.empty()) {
                    const double overflow_area = area(overflow);
                    projection = intersection(projection, corridor_here);
                    if (buildplate_only)
                        polygons_append(enforcers_projection, overflow);
                    polygons_append(overhangs_projection, overflow);
                    CORRIDOR_LOG("[CORRIDOR] layer=" << layer_id << " zona=" << zones[zi].priority
                        << " s343g banda_de_tocones fuera=" << unscale<double>(unscale<double>(overflow_area))
                        << "mm2 -> baja a plomo por el flujo general");
                }
            }
            if (corridor_above.empty())
                continue;

            const double area_before = area(projection);
            const ExPolygons comps_above = union_ex(corridor_above);
            const ExPolygons comps_here  = union_ex(corridor_here);

            if (comps_above.size() == 1 && comps_here.size() == 1) {
                // The single-island case, which is every lofted corridor (§4-bis.1) and the one F0
                // was verified on. Kept as the literal F0 path so that a one-zone plate produces
                // exactly what s284 measured — the component pairing below is strictly the
                // generalisation, never a replacement.
                Vec2d        v       = support_corridor_centroid(corridor_here) - support_corridor_centroid(corridor_above);
                const double v_raw   = v.norm();
                const bool   clamped = v_raw > corridor_d_max;
                if (clamped)
                    // 🔑 s299 — el freno sigue existiendo, pero ahora mide OTRA cosa. Ya no dice
                    // "no te inclines tanto": el ángulo lo eligió el autor de la zona y este tope
                    // se deriva de él. Lo que caza ahora es un corredor cuyo centroide se mueve más
                    // de lo que su propio ángulo permite, que es un bloque dibujado más inclinado
                    // que su ajuste. Con una zona hecha por el gizmo esto debería salir a 0.
                    v *= corridor_d_max / v_raw;
                // 🔎 s286b — LA SONDA QUE DECIDE SI ESTE `v` ES REAL O INVENTADO.
                //
                // Él vio columnas que "nacen en el aire" con huella pequeña e inclinación: la
                // columna muere hacia abajo y lo de arriba queda flotando. La sospecha es que en
                // el tramo VERTICAL que envuelve un parche curvo la sección CRECE al bajar, y un
                // centroide que se mueve porque la forma engorda es indistinguible, con esta
                // medida, de uno que se mueve porque el bloque se inclina. El corredor aplicaría
                // entonces una traslación que nadie pidió y el recorte se comería la columna.
                //
                // Dos números lo zanjan y ninguno cambia el comportamiento:
                //   crece      : la isla de arriba está CONTENIDA en la de aquí (la sección sólo
                //                ha engordado, nada se ha movido de sitio);
                //   fuera_sin_v: cuánta área de la columna se saldría del corredor si NO la
                //                moviéramos. Si es ~0, la traslación era innecesaria — y ése es
                //                el caso a cazar.
                const bool   grows        = diff(corridor_above, corridor_here).empty();
                const double area_out_nov = area(diff(projection, corridor_here));

                const Point t(coord_t(std::lround(v.x())), coord_t(std::lround(v.y())));
                if (t != Point(0, 0))
                    for (Polygon &poly : projection)
                        poly.translate(t);
                // ⚠️ The intersection is the SAFETY NET, not the engine (§4.2). Clipping without
                // translating would empty the column as soon as the block leans; dilating and
                // clipping would instead fatten it until it fills the whole corridor.
                projection = intersection(projection, corridor_here);
                // NEOTKO_SUPPORTZONES_TAG s344f — Y CRECE HACIA LO DIBUJADO, al ritmo de la inclinación.
                // 🔑 Visto por él en Square: el pilar dibujado se abre hacia abajo y el impreso bajaba
                // del mismo ancho, porque aquí sólo se recortaba —nunca crecía—. Ahora, en las zonas
                // del gizmo, la columna gana como mucho `d_max` por capa hacia la sección dibujada
                // (restada la pieza con su hueco): un cono al ángulo de la zona, como el pie del tocón.
                if (zone_gizmo[zi] != 0 && ! projection.empty()) {
                    const Polygons drawn = diff(corridor_here,
                                                offset(layer.lslices, float(scale_(m_support_params.gap_xy))));
                    if (! drawn.empty())
                        projection = union_(projection, intersection(drawn, expand(projection, float(corridor_d_max))));
                }
                const double area_after = area(projection);
                CORRIDOR_LOG("[CORRIDOR] layer=" << layer_id << " z=" << layer.print_z
                    << " zona=" << zones[zi].priority << " islas=1"
                    << " v_aplicado=(" << unscaled<double>(v.x()) << "," << unscaled<double>(v.y()) << ")mm"
                    << " |v|_pedido=" << unscaled<double>(v_raw) << "mm"
                    << " angulo=" << zones[zi].lean_deg << "° dz=" << dz_mm
                    << "mm d_max=" << unscaled<double>(corridor_d_max) << "mm"
                    << (clamped ? " CLAMPED (el bloque se inclina mas que su propio angulo)" : "")
                    << " crece=" << int(grows)
                    << " fuera_sin_v=" << unscale<double>(unscale<double>(area_out_nov)) << "mm2"
                    << " area_pre=" << unscale<double>(unscale<double>(area_before))
                    << " area_post=" << unscale<double>(unscale<double>(area_after)) << " mm2"
                    << ((area_before > 0. && area_after <= 0.) ? "  ← ERROR column emptied by the corridor"
                        : (area_before > corridor_min_area && area_after <= corridor_min_area)
                            ? "  ← ERROR column starved below two extrusions (it will be removed and leave the support above floating)"
                        : (area_before > 0. && area_after < 0.75 * area_before)
                            ? "  ← WARN column lost more than a quarter in one layer"
                            : ""));
            } else {
                // §4.2, the forked corridor: one delta per island, applied to the piece of the
                // column that sits inside that island.
                const std::vector<CorridorShift> shifts = support_corridor_pair_components(corridor_above, corridor_here);
                Polygons rest    = std::move(projection);
                Polygons shifted;
                size_t   n_clamped = 0;
                double   v_max     = 0.;
                for (const CorridorShift &sh : shifts) {
                    if (rest.empty())
                        break;
                    const Polygons island = to_polygons(sh.above);
                    Polygons       part   = intersection(rest, island);
                    if (part.empty())
                        continue;
                    rest = diff(rest, island);
                    Vec2d        v       = sh.v;
                    const double v_raw   = v.norm();
                    if (v_raw > corridor_d_max) {
                        v *= corridor_d_max / v_raw;
                        ++ n_clamped;
                    }
                    v_max = std::max(v_max, v_raw);
                    const Point t(coord_t(std::lround(v.x())), coord_t(std::lround(v.y())));
                    if (t != Point(0, 0))
                        for (Polygon &poly : part)
                            poly.translate(t);
                    polygons_append(shifted, std::move(part));
                }
                // `rest` is whatever sat outside every island of the corridor above. The safety net
                // would have clipped it away anyway; dropping it here just does it one step
                // earlier, and the log says how much so it never disappears quietly.
                const double area_dropped = area(rest);
                projection = shifted.empty() ? Polygons() : intersection(union_(shifted), corridor_here);
                const double area_after = area(projection);
                CORRIDOR_LOG("[CORRIDOR] layer=" << layer_id << " z=" << layer.print_z
                    << " zona=" << zones[zi].priority
                    << " islas_arriba=" << comps_above.size() << " islas_abajo=" << comps_here.size()
                    << " emparejadas=" << shifts.size() << " clamped=" << n_clamped
                    << " |v|_max=" << unscaled<double>(v_max) << "mm"
                    << " angulo=" << zones[zi].lean_deg << "° dz=" << dz_mm
                    << "mm d_max=" << unscaled<double>(corridor_d_max) << "mm"
                    << " area_pre=" << unscale<double>(unscale<double>(area_before))
                    << " area_post=" << unscale<double>(unscale<double>(area_after))
                    << " area_fuera=" << unscale<double>(unscale<double>(area_dropped)) << " mm2"
                    // Mismo detector de desnutrición que en la rama de una isla: una columna
                    // bifurcada muere igual de callada.
                    << ((area_before > 0. && area_after <= 0.) ? "  ← ERROR column emptied by the corridor"
                        : (area_before > corridor_min_area && area_after <= corridor_min_area)
                            ? "  ← ERROR column starved below two extrusions (it will be removed and leave the support above floating)"
                        : (area_before > 0. && area_after < 0.75 * area_before)
                            ? "  ← WARN column lost more than a quarter in one layer"
                            : ""));
            }
        }
        // Collect projections of all contact areas above or at the same level as this top surface.
#ifdef SLIC3R_DEBUG
        Polygons polygons_new;
        Polygons enforcers_new;
#endif // SLIC3R_DEBUG
        for (; contact_idx >= 0 && top_contacts[contact_idx]->print_z > layer.print_z - EPSILON; -- contact_idx) {
            SupportGeneratorLayer &top_contact = *top_contacts[contact_idx];
#ifndef SLIC3R_DEBUG
            Polygons polygons_new;
            Polygons enforcers_new;
#endif // SLIC3R_DEBUG
            // Contact surfaces are expanded away from the object, trimmed by the object.
            // Use a slight positive offset to overlap the touching regions.
#if 0
            // Merge and collect the contact polygons. The contact polygons are inflated, but not extended into a grid form.
            polygons_append(polygons_new,  offset(*top_contact.contact_polygons,  SCALED_EPSILON));
            if (top_contact.enforcer_polygons)
                polygons_append(enforcers_new, offset(*top_contact.enforcer_polygons, SCALED_EPSILON));
#else
            // Consume the contact_polygons. The contact polygons are already expanded into a grid form, and they are a tiny bit smaller
            // than the grid cells.
            polygons_append(polygons_new,  std::move(*top_contact.contact_polygons));
            if (top_contact.enforcer_polygons)
                polygons_append(enforcers_new, std::move(*top_contact.enforcer_polygons));
#endif
            // These are the overhang surfaces. They are touching the object and they are not expanded away from the object.
            // Use a slight positive offset to overlap the touching regions.
            polygons_append(polygons_new, expand(*top_contact.overhang_polygons, float(SCALED_EPSILON)));

            // NEOTKO_SUPPORTZONES_TAG s286 F2 — T1 and the routing of contacts to their zone.
            // docs/FUTURE/SUPPORT_ZONES_PLAN.md §5 T1.
            //
            // 🚨 top_contact_layers() appends what an enforcer marks to the GENERAL overhang and
            // contact polygons too (:1675-1677). Give the enforcer stream a corridor and leave that
            // alone and you get TWO columns: the guided one and a vertical ghost. So the pieces
            // that belong to a zone are carved out of the general stream here and travel only
            // inside their own accumulator.
            //
            // Identity comes from idx_object_layer_above, the object layer whose lslices were
            // intersected with the enforcer slice to make these polygons (:1828). That is exact,
            // not a guess by proximity.
            if (! enforcers_new.empty() && ! zones.empty() && top_contact.idx_object_layer_above != size_t(-1)) {
                const size_t idx_src = top_contact.idx_object_layer_above;
                Polygons     rest    = std::move(enforcers_new);
                enforcers_new.clear();
                size_t       best_zone = size_t(-1);
                double       best_area = 0.;
                const double area_general_pre = area(polygons_new);
                double       area_ghost_total = 0.;

                // 🚨 s286, found in the first build: the general stream does NOT hold the same
                // polygons as the enforcer stream, it holds their REGULARISED copy.
                // fill_contact_layer() runs contact_polygons through
                // extract_support() -> smsSnug -> smooth_outward(closing(p, support_closing_radius))
                // (:857-868, radius hardcoded to 2 mm in SupportGridParams), while
                // new_layer.enforcer_polygons keeps the RAW patch (:1982). Subtract raw from
                // regularised and what survives is a rim up to the closing radius wide, broken by
                // the outward smoothing into a handful of slivers — which then fall straight down
                // as thin ghost columns next to the ramp. F0 never showed them because it
                // translated BOTH streams by the same v, so the rim rode glued to the corridor.
                //
                // So the bite is the halo, not the patch, and the rim is not dropped: it is handed
                // to the zone, where the safety net of §4.2 clips it back to the corridor on the
                // very next layer.
                const float zone_halo = float(scaled<double>(grid_params.support_closing_radius) +
                                              m_support_params.support_material_flow.scaled_width());

                // Priority order = creation order (§6 F2). Progressive subtraction on BOTH streams,
                // so two blocks that overlap in XY produce a partition and not a double count, and
                // the block created first wins the shared piece.
                //
                // 🚨 s286, second build: the ghost has to be split per zone as well. Handing the
                // whole of it to the zone that claimed the most made zone 0 carry zone 1's contact
                // for one layer, so at the seed layer zone 0 printed a blob covering both and the
                // priority trim reported zone 1 as fully swallowed. One layer, but wrong, and it is
                // what fired the ← ERROR in the two-block logs.
                //
                // 🚨 s286b — Y AQUÍ ESTABA EL SEGUNDO REPARTO, que es el que sobrevivió al primero.
                // Arreglar el reparto del área impresa dejó `cedida` a cero y la zona SEGUÍA
                // saliendo un 8% más pequeña con un vecino al lado. La razón: el CONTACTO se
                // repartía igual de exclusivo un nivel más arriba — la primera zona por índice se
                // llevaba la banda compartida y la borraba de `rest`, así que la segunda ya no la
                // veía y arrancaba con menos semilla. Misma regla, otra fase.
                //
                // Ahora la exclusividad es SÓLO entre familias distintas: se recorre por familias,
                // dentro de una familia todas miran el mismo `rest` sin quitárselo unas a otras, y
                // al cerrar la familia se descuenta de golpe lo que ha reclamado. Que dos zonas
                // hermanas se lleven la misma banda es correcto y no duplica nada: sus columnas se
                // funden en el `union_` de más abajo, que es justo lo que se quiere de dos bloques
                // iguales que se tocan.
                std::vector<size_t> zone_order(zones.size());
                std::iota(zone_order.begin(), zone_order.end(), size_t(0));
                std::stable_sort(zone_order.begin(), zone_order.end(),
                                 [&zone_family](size_t a, size_t b) { return zone_family[a] < zone_family[b]; });

                size_t   cur_family = size_t(-1);
                Polygons rest_family;      // lo que la familia actual vio al empezar
                Polygons claimed_family;   // lo que la familia actual ha reclamado
                for (size_t oi = 0; oi <= zone_order.size(); ++ oi) {
                    // Cierre de familia: se descuenta de `rest` todo lo suyo, de una vez.
                    if (oi == zone_order.size() || (cur_family != size_t(-1) && zone_family[zone_order[oi]] != cur_family)) {
                        if (! claimed_family.empty())
                            rest = diff(rest, claimed_family);
                        claimed_family.clear();
                        if (oi == zone_order.size())
                            break;
                    }
                    const size_t zi = zone_order[oi];
                    if (zone_family[zi] != cur_family) {
                        cur_family  = zone_family[zi];
                        rest_family = rest;
                    }
                    const std::vector<Polygons> &zslices = zones[zi].slices;
                    if (idx_src >= zslices.size() || zslices[idx_src].empty())
                        continue;
                    Polygons part;
                    if (! rest_family.empty()) {
                        part = intersection(rest_family, zslices[idx_src]);
                        if (! part.empty())
                            polygons_append(claimed_family, part);
                    }
                    if (! part.empty()) {
                        const double a = area(part);
                        if (a > best_area) {
                            best_area = a;
                            best_zone = zi;
                        }
                    }
                    if (! polygons_new.empty()) {
                        // The halo is what this zone's contact grew into on its way through the
                        // regulariser. It stops at a neighbour's wall: a zone may reclaim its own
                        // coat, never reach into the footprint of another zone.
                        //
                        // 🚨 s286, third build: the wall is the neighbour's EXCLUSIVE footprint,
                        // never the piece the two blocks share. Cutting each halo with the
                        // neighbour's whole slice removed the overlap from BOTH halos at once, so
                        // with two blocks touching nobody claimed the seam and 5.79 mm2 of general
                        // stream survived to fall vertically (general_post != 0 in the touching
                        // log, 0 in the separated one, which is exactly the shape of the bug).
                        // The shared piece already belongs to the higher-priority zone by the rule
                        // above, so leaving it claimable is what makes the two rules agree.
                        Polygons halo = expand(part.empty() ? zslices[idx_src] : part, zone_halo);
                        for (size_t oj = 0; oj < zones.size() && ! halo.empty(); ++ oj) {
                            // 🚨 s286b: una hermana de familia NO es una pared. Tratarla como tal
                            // dejaba la costura entre dos bloques iguales sin dueño, que es el mismo
                            // fallo que este bloque ya documenta más abajo, ahora entre iguales.
                            if (oj == zi || zone_family[oj] == zone_family[zi])
                                continue;
                            const std::vector<Polygons> &oslices = zones[oj].slices;
                            if (idx_src < oslices.size() && ! oslices[idx_src].empty())
                                halo = diff(halo, diff(oslices[idx_src], zslices[idx_src]));
                        }
                        if (! halo.empty()) {
                            Polygons ghost = intersection(polygons_new, halo);
                            if (! ghost.empty()) {
                                polygons_new      = diff(polygons_new, halo);
                                area_ghost_total += area(ghost);
                                polygons_append(part, std::move(ghost));
                            }
                        }
                    }
                    // 🔑 Unconditional: the zone's own contact must land in its accumulator whether
                    // or not there was any ghost to reclaim.
                    if (! part.empty())
                        polygons_append(zones_projection[zi], std::move(part));
                }
                if (! rest.empty()) {
                    if (best_zone != size_t(-1))
                        // A fringe that landed outside every block. It belongs to whoever it bled
                        // from, which is the zone that claimed the most of this contact.
                        polygons_append(zones_projection[best_zone], std::move(rest));
                    else
                        // No zone claimed anything: this is the painted brush, which has no
                        // ModelVolume and therefore no corridor. Unchanged behaviour.
                        polygons_append(enforcers_new, std::move(rest));
                }
                // The number that settles it: with support_type = normal(manual) there is no
                // automatic overhang at all, so "general_post" MUST be 0. Anything left over is a
                // ghost column waiting to be printed. ⚠️ general_pre double-counts, because
                // polygons_new still holds the contact and the overhang copies unmerged; only
                // general_post is a clean figure.
                CORRIDOR_LOG("[CORRIDOR] T1 layer_contacto=" << idx_src
                    << " general_pre=" << unscale<double>(unscale<double>(area_general_pre))
                    << " fantasma_reencaminado=" << unscale<double>(unscale<double>(area_ghost_total))
                    << " general_post=" << unscale<double>(unscale<double>(area(polygons_new))) << " mm2");
            }

            polygons_append(overhangs_projection, union_(polygons_new));
            polygons_append(enforcers_projection, enforcers_new);
        }
        {
            bool any_zone = false;
            for (const Polygons &p : zones_projection)
                if (! p.empty()) {
                    any_zone = true;
                    break;
                }
            // 🚨 s299c — una zona maciza cuenta aunque su acumulador esté vacío, y esto no es un
            // detalle: la columna de una zona maciza NACE de su propia sección, así que la primera
            // capa siempre llega aquí sin nada acumulado. Sin esta línea, el `continue` de abajo se
            // saltaba la capa y la zona no arrancaba nunca.
            //
            // NEOTKO_SUPPORTZONES_TAG s300f — y lo mismo vale para la capa de techo de una zona
            // `roof_only`: es la que arranca la columna llena, así que saltársela es quedarse otra
            // vez con el cascarón.
            if (! any_zone)
                for (size_t zi = 0; zi < zones.size() && ! any_zone; ++ zi)
                    any_zone = zone_seeds_section(zi, size_t(layer_id));
            if (overhangs_projection.empty() && enforcers_projection.empty() && ! any_zone)
                continue;
        }

        // Overhangs_projection will be filled in asynchronously, move it away.
        Polygons overhangs_projection_raw = union_(std::move(overhangs_projection));
        Polygons enforcers_projection_raw = union_(std::move(enforcers_projection));
        // NEOTKO_SUPPORTZONES_TAG s286 F2 — same move-away dance, once per zone.
        std::vector<Polygons> zones_projection_raw(zones.size(), Polygons());
        for (size_t zi = 0; zi < zones.size(); ++ zi) {
            zones_projection_raw[zi] = union_(std::move(zones_projection[zi]));
            // NEOTKO_SUPPORTZONES_TAG s299c — LA ZONA MACIZA: el bloque ES la columna.
            //
            // 🔑 Dicho por el dueño mirando el gcode: "falta medio objeto en el slice". Y la razón
            // es que la columna no salía del bloque, salía del CONTACTO: se sembraba lo que tocaba
            // superficie y ESO era lo que descendía, así que la sección de abajo era la del techo y
            // no la de la forma que él había dibujado.
            //
            // Su propio razonamiento, que es el correcto: lo que está antes del codo es la parte
            // BÁSICA —la que aguanta— y lo que está después es la NECESARIA. La parte básica no
            // tiene por qué justificar su existencia tocando un voladizo; existe porque hace falta
            // algo debajo. Con esto encendido, en cada capa la zona aporta su propia sección, así
            // que el pilar sale como se dibujó: entero.
            //
            // 🚨 Entra por la misma puerta que todo lo demás (`project_support_to_grid` más abajo),
            // así que se recorta contra el objeto y se regulariza igual. No es una vía paralela.
            //
            // NEOTKO_SUPPORTZONES_TAG s300f — la guarda deja de ser «¿es maciza?» y pasa a ser
            // «¿siembra sección esta capa?». Con `solid` encendido son todas, como antes; con
            // `roof_only` son las de techo. Lo de abajo no cambia ni una línea: la resta contra el
            // objeto con `gap_xy` sigue siendo la que impide que la sección entre pegada a la pared.
            if (! zone_seeds_section(zi, size_t(layer_id)))
                continue;
            // 🚨 s299c-bis — Y SE LE RESTA EL OBJETO CON SU HUECO, aquí y no más abajo.
            //
            // Éste fue el fallo de la primera versión de «maciza», y se veía en el gcode como dos
            // cosas que parecían distintas: soportes que el usuario no había dibujado pegados a la
            // pared, y techos de soporte DENTRO de la pieza.
            //
            // La causa era una sola: `project_support_to_grid()` sí recorta contra el objeto, pero
            // con `SCALED_EPSILON` — le vale porque todo lo que le llega por el camino normal ya
            // viene recortado con `gap_xy` desde el contacto (`slices_margin`). La sección de un
            // bloque llega CRUDA, así que entraba pegada al objeto sin hueco ninguno, y la
            // expansión de Snug (`extract_support`) la terminaba de meter dentro.
            //
            // 🔑 El hueco es el mismo `gap_xy` que usa todo el soporte: pedirle a esta feature un
            // número propio sería tener dos separaciones que se separan.
            Polygons sect = diff(zones[zi].slices[layer_id],
                                 offset(layer.lslices, float(scale_(m_support_params.gap_xy))));
            // 🔎 s299c-bis — LA MEDIDA QUE EVITA ABRIR EL GCODE.
            //
            // Dicho por el dueño: "no sé cómo podríamos depurar esto sin tener que procesar un
            // gcode de 60 megas". Estos tres números contestan la pregunta que se hace mirándolo —
            // "¿de dónde sale ese soporte que yo no he dibujado?" — sin salir del log:
            //   pedido   : lo que el bloque ocupa en esta capa;
            //   dentro   : cuánto de eso caía sobre el objeto y se ha tirado. Si es casi todo, el
            //              bloque está metido en la pieza y ahí es donde hay que mirar, no en el
            //              motor;
            //   aportado : lo que de verdad entra a la columna.
            // Se acumulan y se resumen POR ZONA al final del descenso: una línea por capa en una
            // pieza de 600 sería exactamente el ruido que hace inútil un log.
            solid_asked[zi]   += area(zones[zi].slices[layer_id]);
            solid_added[zi]   += area(sect);
            if (! sect.empty())
                ++ solid_layers[zi];
            if (sect.empty())
                continue;
            polygons_append(zones_projection_raw[zi], std::move(sect));
            zones_projection_raw[zi] = union_(zones_projection_raw[zi]);
        }

        tbb::task_group task_group;
        // NEOTKO_SUPPORTZONES_TAG s286 F2 — T1's other half.
        // Bottom contacts used to be detected from the general stream (or, under "on build plate
        // only", from the enforcer one). Now that the zone contacts have LEFT the general stream,
        // detecting from it alone would lose every landing of every zone — a column that never
        // notices it has reached a top surface of the object. So the detector sees the union: the
        // split is about where the column DESCENDS, not about what it is allowed to land on.
        Polygons overhangs_for_bottom_contacts_storage;
        {
            const Polygons &base = buildplate_only ? enforcers_projection_raw : overhangs_projection_raw;
            bool any_zone = false;
            for (const Polygons &p : zones_projection_raw)
                if (! p.empty()) { any_zone = true; break; }
            if (any_zone) {
                overhangs_for_bottom_contacts_storage = base;
                for (size_t zi = 0; zi < zones_projection_raw.size(); ++ zi) {
                    if (zones_projection_raw[zi].empty())
                        continue;
                    // NEOTKO_SUPPORTZONES_TAG s299d — SE POSA DONDE TÚ DIJISTE, NO DONDE PILLE.
                    //
                    // 🔑 Esto es el "¿por qué genera techos dentro de la pieza?" del dueño, y la
                    // respuesta es que no son techos: son SUELOS. `detect_bottom_contacts()` cruza
                    // lo que desciende con las TOP SURFACES del objeto, así que cada vez que la
                    // columna pasa por encima de una repisa —y en una pieza hueca de 2 mm de pared
                    // hay repisas por dentro— se posa en ella y se genera su interfaz de apoyo.
                    // En el visor eso es un parche macizo sobre una superficie del objeto, que es
                    // exactamente lo que él fotografió.
                    //
                    // No es un fallo del motor: un soporte que se topa con la pieza se apoya. Lo
                    // que pasa es que nadie se lo pidió. El gesto dice dos cosas —de dónde cuelga
                    // y DÓNDE ATERRIZA— y sólo la segunda es un apoyo querido.
                    //
                    // Con `land_only` la zona sólo puede posarse en su tramo final; por encima
                    // atraviesa lo que haya sin agarrarse. ⚠️ El resto de la maquinaria no cambia:
                    // la columna sigue descendiendo igual, sólo deja de sembrar contactos de fondo.
                    if (zones[zi].land_only && zone_bottom_layer[zi] >= 0
                        && layer_id > zone_bottom_layer[zi] + ZONE_LANDING_LAYERS)
                        continue;
                    polygons_append(overhangs_for_bottom_contacts_storage, zones_projection_raw[zi]);
                }
                overhangs_for_bottom_contacts_storage = union_(overhangs_for_bottom_contacts_storage);
            } else
                overhangs_for_bottom_contacts_storage = base;
        }
        const Polygons &overhangs_for_bottom_contacts = overhangs_for_bottom_contacts_storage;
        if (! overhangs_for_bottom_contacts.empty())
            // Find the bottom contact layers above the top surfaces of this layer.
            task_group.run([this, &object, &layer, &top_contacts, contact_idx, &layer_storage, &layer_support_areas, &bottom_contacts, &overhangs_for_bottom_contacts
    #ifdef SLIC3R_DEBUG
                , iRun, &polygons_new
    #endif // SLIC3R_DEBUG
                ] {
                    // Find the bottom contact layers above the top surfaces of this layer.
                    SupportGeneratorLayer *layer_new = detect_bottom_contacts(
                        m_slicing_params, m_support_params, object, layer, top_contacts, contact_idx, layer_storage, layer_support_areas, overhangs_for_bottom_contacts
#ifdef SLIC3R_DEBUG
                        , iRun, polygons_new
#endif // SLIC3R_DEBUG
                    );
                    if (layer_new)
                        bottom_contacts.push_back(layer_new);
                });

        Polygons &layer_support_area = layer_support_areas[layer_id];
        Polygons *layer_buildplate_covered = buildplate_covered.empty() ? nullptr : &buildplate_covered[layer_id];
        // Filtering the propagated support columns to two extrusions, overlapping by maximum 20%.
//        float column_propagation_filtering_radius = scaled<float>(0.8 * 0.5 * (m_support_params.support_material_flow.spacing() + m_support_params.support_material_flow.width()));
        task_group.run([&grid_params, &overhangs_projection, &overhangs_projection_raw, &layer, &layer_support_area, layer_buildplate_covered /* , column_propagation_filtering_radius */
#ifdef SLIC3R_DEBUG 
            , iRun, layer_id
#endif /* SLIC3R_DEBUG */
            ] {
                // buildplate_covered[layer_id] will be consumed here.
                std::tie(layer_support_area, overhangs_projection) = project_support_to_grid(layer, grid_params, overhangs_projection_raw, layer_buildplate_covered
#ifdef SLIC3R_DEBUG 
                    , iRun, layer_id, "general"
#endif /* SLIC3R_DEBUG */
                );
                // When propagating support areas downwards, stop propagating the support column if it becomes too thin to be printable.
                //overhangs_projection = opening(overhangs_projection, column_propagation_filtering_radius);
            });

        Polygons layer_support_area_enforcers;
        if (! enforcers_projection_raw.empty())
            // Project the enforcers polygons downwards, don't trim them with the "buildplate only" polygons.
            task_group.run([&grid_params, &enforcers_projection, &enforcers_projection_raw, &layer, &layer_support_area_enforcers
#ifdef SLIC3R_DEBUG 
                , iRun, layer_id
#endif /* SLIC3R_DEBUG */
            ]{
                std::tie(layer_support_area_enforcers, enforcers_projection) = project_support_to_grid(layer, grid_params, enforcers_projection_raw, nullptr
#ifdef SLIC3R_DEBUG 
                    , iRun, layer_id, "enforcers"
#endif /* SLIC3R_DEBUG */
                );
            });

        // NEOTKO_SUPPORTZONES_TAG s286 F2 — one grid projection per zone, and it has to be one per
        // zone: union them first and the columns of two neighbouring zones merge into a single
        // blob, so on the next layer down there is no longer anything for either corridor to
        // steer. The identity has to survive the propagation, not just the collection.
        std::vector<Polygons> zones_layer_area(zones.size(), Polygons());
        for (size_t zi = 0; zi < zones.size(); ++ zi) {
            if (zones_projection_raw[zi].empty())
                continue;
            task_group.run([&grid_params, &zones_projection, &zones_projection_raw, &layer, &zones_layer_area, zi
#ifdef SLIC3R_DEBUG 
                , iRun, layer_id
#endif /* SLIC3R_DEBUG */
            ]{
                std::tie(zones_layer_area[zi], zones_projection[zi]) = project_support_to_grid(layer, grid_params, zones_projection_raw[zi], nullptr
#ifdef SLIC3R_DEBUG 
                    , iRun, layer_id, "zone"
#endif /* SLIC3R_DEBUG */
                );
            });
        }

        task_group.wait();

        // NEOTKO_SUPPORTZONES_TAG s304 — EL TECHO, ESTA VEZ DONDE MUERDE.
        //
        // 🔑 `project_support_to_grid()` devuelve DOS cosas: lo que se imprime en esta capa
        // (`out.first`) y el acarreo que sigue bajando (`out.second`). Con `support_style` distinto
        // de Snug las dos salen CUANTIZADAS A CELDAS por `EdgeGrid::contours_simplified()`: toda
        // celda que el poligono roza se rellena entera. Para lo que se imprime eso es la gracia de
        // Grid (el zig-zag corre por las lineas de la rejilla) y no se toca. Para el ACARREO es una
        // bomba, porque el corredor lo traslada una fraccion de celda en cada capa, el poligono
        // deja de estar alineado y la siguiente cuantizacion redondea hacia fuera otra vez. Medido
        // con la misma pieza cambiando solo `support_base_pattern_spacing`:
        //     2,5 mm ⇒ celda 2,83 mm ⇒ `sqrt(area)` crece 2,810 mm/capa
        //     5,0 mm ⇒ celda 5,33 mm ⇒ `sqrt(area)` crece 5,318 mm/capa
        // Un 0,7% de error contra la celda. 303 capas asi son 723.092 mm2, un cuadrado de 850 mm
        // de lado: el «Cthulhu-Support» del dueño. Con Snug (`closing` + `smooth_outward`, que
        // conservan el area) el mismo codigo se portaba bien, y por eso el fallo parecia del estilo.
        //
        // 🔑 La invariante: EL ACARREO NO PUEDE SER MAS ANCHO QUE LO QUE LO ALIMENTO. `out.second`
        // ya pretende eso —se pide con `expansion_to_propagate = -3` justo «to keep the interface
        // and base layers from growing»— y la cuantizacion se lo come. Recortarlo contra su propio
        // `raw` es decirle esa intencion con geometria en vez de con un epsilon.
        //
        // ⚠️ Solo el stream de ZONAS. El general y el de enforcers se quedan tal cual: ahi no hay
        // corredor que traslade nada, asi que no hay ratchet, y tocarlos seria arriesgar el soporte
        // automatico de todo el mundo por un bug que no es suyo.
        //
        // ⚠️ Y solo el ACARREO, nunca `zones_layer_area` (lo que se imprime). Con Grid la columna
        // tiene que seguir saliendo a bloques de celda: es lo que el dueño quiere ver.
        for (size_t zi = 0; zi < zones.size(); ++ zi) {
            if (zones_projection_raw[zi].empty() || zones_projection[zi].empty())
                continue;
            const double before = area(zones_projection[zi]);
            zones_projection[zi] = intersection(zones_projection[zi], zones_projection_raw[zi]);
            const double bite = before - area(zones_projection[zi]);
            if (bite > 0.) {
                grid_bite_total[zi] += bite;
                grid_bite_max[zi]    = std::max(grid_bite_max[zi], bite);
                ++ grid_bite_layers[zi];
            }
        }

        if (! layer_support_area_enforcers.empty()) {
            if (layer_support_area.empty())
                layer_support_area = std::move(layer_support_area_enforcers);
            else
                layer_support_area = union_(layer_support_area, layer_support_area_enforcers);
        }

        // NEOTKO_SUPPORTZONES_TAG s286 F2 — the zones get out of each other's way (§6 F2).
        // Same idea as neighbor_occupancy() + trim_support_layers_by_object() from s225, one level
        // down: zone k is clipped against everything zones 0..k-1 already claimed on this layer.
        //
        // 🔑 Only the AREA THAT GETS PRINTED is clipped, never the accumulator that keeps
        // descending. Clipping the carry would let a zone erode its neighbour's column layer after
        // layer until it vanished, and a column that disappears halfway down is exactly the
        // failure mode T7 warns about. Clipped here, the rule stays a rule about who prints what.
        if (! zones.empty()) {
            // Lo reclamado, PARTIDO POR FAMILIA: una zona sólo se aparta de las familias ajenas.
            // Dentro de su familia no se recorta nada, así que dos bloques iguales que se tocan
            // aportan los dos su área y el union_ de abajo los funde en una sola columna.
            std::vector<Polygons> claimed_by_family(n_families, Polygons());
            for (size_t zi = 0; zi < zones.size(); ++ zi) {
                Polygons &za = zones_layer_area[zi];
                if (za.empty())
                    continue;
                Polygons claimed_so_far;
                for (size_t f = 0; f < n_families; ++ f)
                    if (f != zone_family[zi] && ! claimed_by_family[f].empty())
                        polygons_append(claimed_so_far, claimed_by_family[f]);
                if (! claimed_so_far.empty()) {
                    claimed_so_far = union_(claimed_so_far);
                    const double before = area(za);
                    za = diff(za, claimed_so_far);
                    const double after = area(za);
                    if (after < before - EPSILON)
                        CORRIDOR_LOG("[CORRIDOR] layer=" << layer_id << " z=" << layer.print_z
                            << " zona=" << zones[zi].priority << " cedida a zonas de mas prioridad: "
                            << unscale<double>(unscale<double>(before - after)) << " mm2 de "
                            << unscale<double>(unscale<double>(before)) << " mm2"
                            << ((after <= 0.) ? "  ← ERROR zone fully swallowed by a higher priority one" : ""));
                    if (za.empty())
                        continue;
                }
                polygons_append(claimed_by_family[zone_family[zi]], za);
                claimed_by_family[zone_family[zi]] = union_(claimed_by_family[zone_family[zi]]);
                // s286c: lo que esta familia imprime en esta capa, guardado para el toolpath.
                if (layer_id < family_areas.areas.size())
                    polygons_append(family_areas.areas[layer_id][zone_family[zi]], za);
                if (layer_support_area.empty())
                    layer_support_area = za;
                else
                    layer_support_area = union_(layer_support_area, za);
            }
        }
    } // over all layers downwards

    // 🔎 s304 — el resumen del mordisco de la rejilla. Una linea por zona.
    //
    // Como se lee: `medio` casi igual a `max` y `capas` casi todas ⇒ es la cuantizacion de Grid
    // haciendo su trabajo y el techo devolviendola a su sitio, o sea sano. Un `max` que se dispara
    // muy por encima del medio ⇒ algo aporta area por otra puerta y hay que buscarla. Con Snug
    // esta linea tiene que salir a cero o no salir: alli no hay rejilla que redondear.
    for (size_t zi = 0; zi < zones.size(); ++ zi) {
        if (grid_bite_layers[zi] == 0)
            continue;
        CORRIDOR_LOG("[CORRIDOR] s304 zona=" << zones[zi].priority
            << " techo de la rejilla: capas=" << grid_bite_layers[zi]
            << " medio=" << unscale<double>(unscale<double>(grid_bite_total[zi] / double(grid_bite_layers[zi])))
            << "mm2 max=" << unscale<double>(unscale<double>(grid_bite_max[zi]))
            << "mm2 total=" << unscale<double>(unscale<double>(grid_bite_total[zi])) << "mm2");
    }

    // 🔎 s299c-bis — el resumen de las zonas macizas. Una línea por zona, no por capa.
    // NEOTKO_SUPPORTZONES_TAG s300f — y de las que siembran sólo en su techo, que si no se quedaban
    // sin línea justo en el modo nuevo: la pregunta «¿por qué me sale hueco?» se contesta aquí.
    for (size_t zi = 0; zi < zones.size(); ++ zi) {
        const bool solid_zone = zones[zi].solid;
        if (! solid_zone && solid_layers[zi] == 0)
            continue;
        const double asked = unscale<double>(unscale<double>(solid_asked[zi]));
        const double added = unscale<double>(unscale<double>(solid_added[zi]));
        const double inside = asked - added;
        CORRIDOR_LOG("[CORRIDOR] s299c zona=" << zones[zi].priority
            << " nombre=\"" << (zones[zi].model_volume ? zones[zi].model_volume->name : std::string("?")) << "\""
            << (solid_zone ? " MACIZA capas=" : " TECHO capas=") << solid_layers[zi]
            << " pedido=" << asked << "mm2"
            << " dentro_del_objeto=" << inside << "mm2"
            << " aportado=" << added << "mm2"
            << ((asked > 0. && added < 0.05 * asked)
                    ? "  ← ERROR el bloque esta practicamente entero dentro de la pieza: no va a salir columna"
                : (asked > 0. && inside > 0.5 * asked)
                    ? "  ← WARN mas de la mitad del bloque cae dentro de la pieza"
                    : ""));
    }

    // s286c: se publica SIEMPRE, también con una sola familia — así el consumidor no tiene que
    // distinguir "no calculado" de "trivial", y `trivial()` es la única pregunta que hace.
    for (auto &per_layer : family_areas.areas)
        for (Polygons &p : per_layer)
            if (! p.empty())
                p = union_(p);
    object.set_support_family_areas(std::move(family_areas));

    std::reverse(bottom_contacts.begin(), bottom_contacts.end());
    trim_support_layers_by_object(object, bottom_contacts, m_slicing_params.gap_support_object, m_slicing_params.gap_object_support, m_support_params.gap_xy);
    return bottom_contacts;
}

// Trim the top_contacts layers with the bottom_contacts layers if they overlap, so there would not be enough vertical space for both of them.
void PrintObjectSupportMaterial::trim_top_contacts_by_bottom_contacts(
    const PrintObject &object, const SupportGeneratorLayersPtr &bottom_contacts, SupportGeneratorLayersPtr &top_contacts) const
{
    tbb::parallel_for(tbb::blocked_range<int>(0, int(top_contacts.size())),
        [&bottom_contacts, &top_contacts](const tbb::blocked_range<int>& range) {
            int idx_bottom_overlapping_first = -2;
            // For all top contact layers, counting downwards due to the way idx_higher_or_equal caches the last index to avoid repeated binary search.
            for (int idx_top = range.end() - 1; idx_top >= range.begin(); -- idx_top) {
                SupportGeneratorLayer &layer_top = *top_contacts[idx_top];
                // Find the first bottom layer overlapping with layer_top.
                idx_bottom_overlapping_first = idx_lower_or_equal(bottom_contacts, idx_bottom_overlapping_first, [&layer_top](const SupportGeneratorLayer *layer_bottom){ return layer_bottom->bottom_print_z() - EPSILON <= layer_top.bottom_z; });
                // For all top contact layers overlapping with the thick bottom contact layer:
                for (int idx_bottom_overlapping = idx_bottom_overlapping_first; idx_bottom_overlapping >= 0; -- idx_bottom_overlapping) {
                    const SupportGeneratorLayer &layer_bottom = *bottom_contacts[idx_bottom_overlapping];
                    assert(layer_bottom.bottom_print_z() - EPSILON <= layer_top.bottom_z);
                    if (layer_top.print_z < layer_bottom.print_z + EPSILON) {
                        // Layers overlap. Trim layer_top with layer_bottom.
                        layer_top.polygons = diff(layer_top.polygons, layer_bottom.polygons);
                    } else
                        break;
                }
            }
        });
}

SupportGeneratorLayersPtr PrintObjectSupportMaterial::raft_and_intermediate_support_layers(
    const PrintObject   &object,
    const SupportGeneratorLayersPtr   &bottom_contacts,
    const SupportGeneratorLayersPtr   &top_contacts,
    SupportGeneratorLayerStorage      &layer_storage) const
{
    SupportGeneratorLayersPtr intermediate_layers;

    // Collect and sort the extremes (bottoms of the top contacts and tops of the bottom contacts).
    SupportGeneratorLayersPtr extremes;
    extremes.reserve(top_contacts.size() + bottom_contacts.size());
    for (size_t i = 0; i < top_contacts.size(); ++ i)
        // Bottoms of the top contact layers. In case of non-soluble supports,
        // the top contact layer thickness is not known yet.
        extremes.push_back(top_contacts[i]);
    for (size_t i = 0; i < bottom_contacts.size(); ++ i)
        // Tops of the bottom contact layers.
        extremes.push_back(bottom_contacts[i]);
    if (extremes.empty())
        return intermediate_layers;

    auto layer_extreme_lower = [](const SupportGeneratorLayer *l1, const SupportGeneratorLayer *l2) {
        coordf_t z1 = l1->extreme_z();
        coordf_t z2 = l2->extreme_z();
        // If the layers are aligned, return the top contact surface first.
        return z1 < z2 || (z1 == z2 && l1->layer_type == SupporLayerType::TopContact && l2->layer_type == SupporLayerType::BottomContact);
    };
    std::sort(extremes.begin(), extremes.end(), layer_extreme_lower);

    assert(extremes.empty() || 
        (extremes.front()->extreme_z() > m_slicing_params.raft_interface_top_z - EPSILON && 
          (m_slicing_params.raft_layers() == 1 || // only raft contact layer
           extremes.front()->layer_type == SupporLayerType::TopContact || // first extreme is a top contact layer
           extremes.front()->extreme_z() > m_slicing_params.first_print_layer_height - EPSILON)));

    bool synchronize = this->synchronize_layers();

#ifdef _DEBUG
    // Verify that the extremes are separated by m_support_layer_height_min.
    for (size_t i = 1; i < extremes.size(); ++ i) {
        assert(extremes[i]->extreme_z() - extremes[i-1]->extreme_z() == 0. ||
               extremes[i]->extreme_z() - extremes[i-1]->extreme_z() > m_support_params.support_layer_height_min - EPSILON);
        assert(extremes[i]->extreme_z() - extremes[i-1]->extreme_z() > 0. ||
               extremes[i]->layer_type == extremes[i-1]->layer_type ||
               (extremes[i]->layer_type == SupporLayerType::BottomContact && extremes[i - 1]->layer_type == SupporLayerType::TopContact));
    }
#endif

    // Generate intermediate layers.
    // The first intermediate layer is the same as the 1st layer if there is no raft,
    // or the bottom of the first intermediate layer is aligned with the bottom of the raft contact layer.
    // Intermediate layers are always printed with a normal extrusion flow (non-bridging).
    size_t idx_layer_object = 0;
    size_t idx_extreme_first = 0;
    if (! extremes.empty() && std::abs(extremes.front()->extreme_z() - m_slicing_params.raft_interface_top_z) < EPSILON) {
        // This is a raft contact layer, its height has been decided in this->top_contact_layers().
        // Ignore this layer when calculating the intermediate support layers.
        assert(extremes.front()->layer_type == SupporLayerType::TopContact);
        ++ idx_extreme_first;
    }
    for (size_t idx_extreme = idx_extreme_first; idx_extreme < extremes.size(); ++ idx_extreme) {
        SupportGeneratorLayer      *extr2  = extremes[idx_extreme];
        coordf_t      extr2z = extr2->extreme_z();
        if (std::abs(extr2z - m_slicing_params.first_print_layer_height) < EPSILON) {
            // This is a bottom of a synchronized (or soluble) top contact layer, its height has been decided in this->top_contact_layers().
            assert(extr2->layer_type == SupporLayerType::TopContact);
            assert(std::abs(extr2->bottom_z - m_slicing_params.first_print_layer_height) < EPSILON);
            assert(extr2->print_z >= m_slicing_params.first_print_layer_height + m_support_params.support_layer_height_min - EPSILON);
            if (intermediate_layers.empty() || intermediate_layers.back()->print_z < m_slicing_params.first_print_layer_height) {
                SupportGeneratorLayer &layer_new = layer_storage.allocate(SupporLayerType::Intermediate);
                layer_new.bottom_z = 0.;
                layer_new.print_z  = m_slicing_params.first_print_layer_height;
                layer_new.height   = m_slicing_params.first_print_layer_height;
                intermediate_layers.push_back(&layer_new);
            }
            continue;
        }
        assert(extr2z >= m_slicing_params.raft_interface_top_z + EPSILON);
        assert(extr2z >= m_slicing_params.first_print_layer_height + EPSILON);
        SupportGeneratorLayer      *extr1  = (idx_extreme == idx_extreme_first) ? nullptr : extremes[idx_extreme - 1];
        // Fuse a support layer firmly to the raft top interface (not to the raft contacts).
        coordf_t      extr1z = (extr1 == nullptr) ? m_slicing_params.raft_interface_top_z : extr1->extreme_z();
        assert(extr2z >= extr1z);
        assert(extr2z > extr1z || (extr1 != nullptr && extr2->layer_type == SupporLayerType::BottomContact));
        if (std::abs(extr1z) < EPSILON) {
            // This layer interval starts with the 1st layer. Print the 1st layer using the prescribed 1st layer thickness.
            // assert(! m_slicing_params.has_raft()); RaftingEdition: unclear where the issue is: assert fails with 1-layer raft & base supports
            assert(intermediate_layers.empty() || intermediate_layers.back()->print_z <= m_slicing_params.first_print_layer_height);
            // At this point only layers above first_print_layer_heigth + EPSILON are expected as the other cases were captured earlier.
            assert(extr2z >= m_slicing_params.first_print_layer_height + EPSILON);
            // Generate a new intermediate layer.
            SupportGeneratorLayer &layer_new = layer_storage.allocate(SupporLayerType::Intermediate);
            layer_new.bottom_z = 0.;
            layer_new.print_z  = extr1z = m_slicing_params.first_print_layer_height;
            layer_new.height   = extr1z;
            intermediate_layers.push_back(&layer_new);
            // Continue printing the other layers up to extr2z.
        }
        coordf_t      dist   = extr2z - extr1z;
        assert(dist >= 0.);
        if (dist == 0.)
            continue;
        // The new layers shall be at least m_support_layer_height_min thick.
        assert(dist >= m_support_params.support_layer_height_min - EPSILON);
        if (synchronize) {
            // Emit support layers synchronized with the object layers.
            // Find the first object layer, which has its print_z in this support Z range.
            while (idx_layer_object < object.layers().size() && object.layers()[idx_layer_object]->print_z < extr1z + EPSILON)
                ++ idx_layer_object;
            if (idx_layer_object == 0 && extr1z == m_slicing_params.raft_interface_top_z) {
                // Insert one base support layer below the object.
                SupportGeneratorLayer &layer_new = layer_storage.allocate(SupporLayerType::Intermediate);
                layer_new.print_z  = m_slicing_params.object_print_z_min;
                layer_new.bottom_z = m_slicing_params.raft_interface_top_z;
                layer_new.height   = layer_new.print_z - layer_new.bottom_z;
                intermediate_layers.push_back(&layer_new);
            }
            // Emit all intermediate support layers synchronized with object layers up to extr2z.
            for (; idx_layer_object < object.layers().size() && object.layers()[idx_layer_object]->print_z < extr2z + EPSILON; ++ idx_layer_object) {
                SupportGeneratorLayer &layer_new = layer_storage.allocate(SupporLayerType::Intermediate);
                layer_new.print_z  = object.layers()[idx_layer_object]->print_z;
                layer_new.height   = object.layers()[idx_layer_object]->height;
                layer_new.bottom_z = (idx_layer_object > 0) ? object.layers()[idx_layer_object - 1]->print_z : (layer_new.print_z - layer_new.height);
                assert(intermediate_layers.empty() || intermediate_layers.back()->print_z < layer_new.print_z + EPSILON);
                intermediate_layers.push_back(&layer_new);
            }
        } else {
            // Insert intermediate layers.
            size_t        n_layers_extra = size_t(ceil(dist / m_slicing_params.max_suport_layer_height)); 
            assert(n_layers_extra > 0);
            coordf_t      step   = dist / coordf_t(n_layers_extra);
            if (extr1 != nullptr && extr1->layer_type == SupporLayerType::TopContact &&
                extr1->print_z + m_support_params.support_layer_height_min > extr1->bottom_z + step) {
                // The bottom extreme is a bottom of a top surface. Ensure that the gap 
                // between the 1st intermediate layer print_z and extr1->print_z is not too small.
                assert(extr1->bottom_z + m_support_params.support_layer_height_min < extr1->print_z + EPSILON);
                // Generate the first intermediate layer.
                SupportGeneratorLayer &layer_new = layer_storage.allocate(SupporLayerType::Intermediate);
                layer_new.bottom_z = extr1->bottom_z;
                layer_new.print_z  = extr1z = extr1->print_z;
                layer_new.height   = extr1->height;
                intermediate_layers.push_back(&layer_new);
                dist = extr2z - extr1z;
                n_layers_extra = size_t(ceil(dist / m_slicing_params.max_suport_layer_height));
                if (n_layers_extra == 0)
                    continue;
                // Continue printing the other layers up to extr2z.
                step = dist / coordf_t(n_layers_extra);
            }
            if (! m_slicing_params.soluble_interface && extr2->layer_type == SupporLayerType::TopContact) {
                // This is a top interface layer, which does not have a height assigned yet. Do it now.
                assert(extr2->height == 0.);
                assert(extr1z > m_slicing_params.first_print_layer_height - EPSILON);
                extr2->height = step;
                extr2->bottom_z = extr2z = extr2->print_z - step;
                if (-- n_layers_extra == 0)
                    continue;
            }
            coordf_t extr2z_large_steps = extr2z;
            // Take the largest allowed step in the Z axis until extr2z_large_steps is reached.
            for (size_t i = 0; i < n_layers_extra; ++ i) {
                SupportGeneratorLayer &layer_new = layer_storage.allocate(SupporLayerType::Intermediate);
                if (i + 1 == n_layers_extra) {
                    // Last intermediate layer added. Align the last entered layer with extr2z_large_steps exactly.
                    layer_new.bottom_z = (i == 0) ? extr1z : intermediate_layers.back()->print_z;
                    layer_new.print_z = extr2z_large_steps;
                    layer_new.height = layer_new.print_z - layer_new.bottom_z;
                }
                else {
                    // Intermediate layer, not the last added.
                    layer_new.height = step;
                    layer_new.bottom_z = extr1z + i * step;
                    layer_new.print_z = layer_new.bottom_z + step;
                }
                assert(intermediate_layers.empty() || intermediate_layers.back()->print_z <= layer_new.print_z);
                intermediate_layers.push_back(&layer_new);
            }
        }
    }

#ifdef _DEBUG
    for (size_t i = 0; i < top_contacts.size(); ++i)
        assert(top_contacts[i]->height > 0.);
#endif /* _DEBUG */
    
    return intermediate_layers;
}

// At this stage there shall be intermediate_layers allocated between bottom_contacts and top_contacts, but they have no polygons assigned.
// Also the bottom/top_contacts shall have a layer thickness assigned already.
void PrintObjectSupportMaterial::generate_base_layers(
    const PrintObject   &object,
    const SupportGeneratorLayersPtr   &bottom_contacts,
    const SupportGeneratorLayersPtr   &top_contacts,
    SupportGeneratorLayersPtr         &intermediate_layers,
    const std::vector<Polygons> &layer_support_areas) const
{
#ifdef SLIC3R_DEBUG
    static int iRun = 0;
#endif /* SLIC3R_DEBUG */

    if (top_contacts.empty())
        // No top contacts -> no intermediate layers will be produced.
        return;

    BOOST_LOG_TRIVIAL(debug) << "PrintObjectSupportMaterial::generate_base_layers() in parallel - start";
    tbb::parallel_for(
        tbb::blocked_range<size_t>(0, intermediate_layers.size()),
        [&object, &bottom_contacts, &top_contacts, &intermediate_layers, &layer_support_areas](const tbb::blocked_range<size_t>& range) {
            // index -2 means not initialized yet, -1 means intialized and decremented to 0 and then -1.
            int idx_top_contact_above           = -2;
            int idx_bottom_contact_overlapping  = -2;
            int idx_object_layer_above          = -2;
            // Counting down due to the way idx_lower_or_equal caches indices to avoid repeated binary search over the complete sequence.
            for (int idx_intermediate = int(range.end()) - 1; idx_intermediate >= int(range.begin()); -- idx_intermediate)
            {
                BOOST_LOG_TRIVIAL(trace) << "Support generator - generate_base_layers - creating layer " << 
                    idx_intermediate << " of " << intermediate_layers.size();
                SupportGeneratorLayer &layer_intermediate = *intermediate_layers[idx_intermediate];
                // Layers must be sorted by print_z. 
                assert(idx_intermediate == 0 || layer_intermediate.print_z >= intermediate_layers[idx_intermediate - 1]->print_z);

                // Find a top_contact layer touching the layer_intermediate from above, if any, and collect its polygons into polygons_new.
                // New polygons for layer_intermediate.
                Polygons polygons_new;

                // Use the precomputed layer_support_areas. "idx_object_layer_above": above means above since the last iteration, not above after this call.
                idx_object_layer_above = idx_lower_or_equal(object.layers().begin(), object.layers().end(), idx_object_layer_above,
                    [&layer_intermediate](const Layer* layer) { return layer->print_z <= layer_intermediate.print_z + EPSILON; });

                // Polygons to trim polygons_new.
                Polygons polygons_trimming; 

                // Trimming the base layer with any overlapping top layer.
                // Following cases are recognized:
                // 1) top.bottom_z >= base.top_z -> No overlap, no trimming needed.
                // 2) base.bottom_z >= top.print_z -> No overlap, no trimming needed.
                // 3) base.print_z > top.print_z  && base.bottom_z >= top.bottom_z -> Overlap, which will be solved inside generate_toolpaths() by reducing the base layer height where it overlaps the top layer. No trimming needed here.
                // 4) base.print_z > top.bottom_z && base.bottom_z < top.bottom_z -> Base overlaps with top.bottom_z. This must not happen.
                // 5) base.print_z <= top.print_z  && base.bottom_z >= top.bottom_z -> Base is fully inside top. Trim base by top.
                idx_top_contact_above = idx_lower_or_equal(top_contacts, idx_top_contact_above, 
                    [&layer_intermediate](const SupportGeneratorLayer *layer){ return layer->bottom_z <= layer_intermediate.print_z - EPSILON; });
                // Collect all the top_contact layer intersecting with this layer.
                for (int idx_top_contact_overlapping = idx_top_contact_above; idx_top_contact_overlapping >= 0; -- idx_top_contact_overlapping) {
                    SupportGeneratorLayer &layer_top_overlapping = *top_contacts[idx_top_contact_overlapping];
                    if (layer_top_overlapping.print_z < layer_intermediate.bottom_z + EPSILON)
                        break;
                    // Base must not overlap with top.bottom_z.
                    assert(! (layer_intermediate.print_z > layer_top_overlapping.bottom_z + EPSILON && layer_intermediate.bottom_z < layer_top_overlapping.bottom_z - EPSILON));
                    if (layer_intermediate.print_z <= layer_top_overlapping.print_z + EPSILON && layer_intermediate.bottom_z >= layer_top_overlapping.bottom_z - EPSILON)
                        // Base is fully inside top. Trim base by top.
                        polygons_append(polygons_trimming, layer_top_overlapping.polygons);
                }

                if (idx_object_layer_above < 0) {
                    // layer_support_areas are synchronized with object layers and they contain projections of the contact layers above them.
                    // This intermediate layer is not above any object layer, thus there is no information in layer_support_areas about
                    // towers supporting contact layers intersecting the first object layer. Project these contact layers now.
                    polygons_new = layer_support_areas.front();
                    double first_layer_z = object.layers().front()->print_z;
                    for (int i = idx_top_contact_above + 1; i < int(top_contacts.size()); ++ i) {
                        SupportGeneratorLayer &contacts = *top_contacts[i];
                        if (contacts.print_z > first_layer_z + EPSILON)
                            break;
                        assert(contacts.bottom_z > layer_intermediate.print_z - EPSILON);
                        polygons_append(polygons_new, contacts.polygons);
                    }
                } else
                    polygons_new = layer_support_areas[idx_object_layer_above];

                // Trimming the base layer with any overlapping bottom layer.
                // Following cases are recognized:
                // 1) bottom.bottom_z >= base.top_z -> No overlap, no trimming needed.
                // 2) base.bottom_z >= bottom.print_z -> No overlap, no trimming needed.
                // 3) base.print_z > bottom.bottom_z && base.bottom_z < bottom.bottom_z -> Overlap, which will be solved inside generate_toolpaths() by reducing the bottom layer height where it overlaps the base layer. No trimming needed here.
                // 4) base.print_z > bottom.print_z  && base.bottom_z >= bottom.print_z -> Base overlaps with bottom.print_z. This must not happen.
                // 5) base.print_z <= bottom.print_z && base.bottom_z >= bottom.bottom_z -> Base is fully inside top. Trim base by top.
                idx_bottom_contact_overlapping = idx_lower_or_equal(bottom_contacts, idx_bottom_contact_overlapping, 
                    [&layer_intermediate](const SupportGeneratorLayer *layer){ return layer->bottom_print_z() <= layer_intermediate.print_z - EPSILON; });
                // Collect all the bottom_contacts layer intersecting with this layer.
                for (int i = idx_bottom_contact_overlapping; i >= 0; -- i) {
                    SupportGeneratorLayer &layer_bottom_overlapping = *bottom_contacts[i];
                    if (layer_bottom_overlapping.print_z < layer_intermediate.bottom_print_z() + EPSILON)
                        break; 
                    // Base must not overlap with bottom.top_z.
                    assert(! (layer_intermediate.print_z > layer_bottom_overlapping.print_z + EPSILON && layer_intermediate.bottom_z < layer_bottom_overlapping.print_z - EPSILON));
                    if (layer_intermediate.print_z <= layer_bottom_overlapping.print_z + EPSILON && layer_intermediate.bottom_z >= layer_bottom_overlapping.bottom_print_z() - EPSILON)
                        // Base is fully inside bottom. Trim base by bottom.
                        polygons_append(polygons_trimming, layer_bottom_overlapping.polygons);
                }

        #ifdef SLIC3R_DEBUG
                {
                    BoundingBox bbox = get_extents(polygons_new);
                    bbox.merge(get_extents(polygons_trimming));
                    ::Slic3r::SVG svg(debug_out_path("support-intermediate-layers-raw-%d-%lf.svg", iRun, layer_intermediate.print_z), bbox);
                    svg.draw(union_ex(polygons_new),                    "blue", 0.5f);
                    svg.draw(to_polylines(polygons_new),                "blue");
                    svg.draw(union_safety_offset_ex(polygons_trimming), "red", 0.5f);
                    svg.draw(to_polylines(polygons_trimming),           "red");
                }
        #endif /* SLIC3R_DEBUG */

                // Trim the polygons, store them.
                if (polygons_trimming.empty())
                    layer_intermediate.polygons = std::move(polygons_new);
                else
                    layer_intermediate.polygons = diff(
                        polygons_new,
                        polygons_trimming,
                        ApplySafetyOffset::Yes); // safety offset to merge the touching source polygons
                layer_intermediate.layer_type = SupporLayerType::Base;

        #if 0
                    // coordf_t fillet_radius_scaled = scale_(m_object_config->support_base_pattern_spacing);
                    // Fillet the base polygons and trim them again with the top, interface and contact layers.
                    $base->{$i} = diff(
                        offset2(
                            $base->{$i}, 
                            $fillet_radius_scaled, 
                            -$fillet_radius_scaled,
                            # Use a geometric offsetting for filleting.
                            JT_ROUND,
                            0.2*$fillet_radius_scaled),
                        $trim_polygons,
                        false); // don't apply the safety offset.
                }
        #endif
            }
        });
    BOOST_LOG_TRIVIAL(debug) << "PrintObjectSupportMaterial::generate_base_layers() in parallel - end";

#ifdef SLIC3R_DEBUG
    for (SupportGeneratorLayersPtr::const_iterator it = intermediate_layers.begin(); it != intermediate_layers.end(); ++it)
        ::Slic3r::SVG::export_expolygons(
            debug_out_path("support-intermediate-layers-untrimmed-%d-%lf.svg", iRun, (*it)->print_z),
            union_ex((*it)->polygons));
    ++ iRun;
#endif /* SLIC3R_DEBUG */

    this->trim_support_layers_by_object(object, intermediate_layers, m_slicing_params.gap_support_object, m_slicing_params.gap_object_support, m_support_params.gap_xy);
}

void PrintObjectSupportMaterial::trim_support_layers_by_object(
    const PrintObject   &object,
    SupportGeneratorLayersPtr         &support_layers,
    const coordf_t       gap_extra_above,
    const coordf_t       gap_extra_below,
    const coordf_t       gap_xy) const
{
    const float gap_xy_scaled = float(scale_(gap_xy));

    // Collect non-empty layers to be processed in parallel.
    // This is a good idea as pulling a thread from a thread pool for an empty task is expensive.
    SupportGeneratorLayersPtr nonempty_layers;
    nonempty_layers.reserve(support_layers.size());
    for (size_t idx_layer = 0; idx_layer < support_layers.size(); ++ idx_layer) {
        SupportGeneratorLayer *support_layer = support_layers[idx_layer];
        if (! support_layer->polygons.empty() && support_layer->print_z >= m_slicing_params.raft_contact_top_z + EPSILON)
            // Non-empty support layer and not a raft layer.
            nonempty_layers.push_back(support_layer);
    }

    // For all intermediate support layers:
    BOOST_LOG_TRIVIAL(debug) << "PrintObjectSupportMaterial::trim_support_layers_by_object() in parallel - start";
    tbb::parallel_for(
        tbb::blocked_range<size_t>(0, nonempty_layers.size()),
        [this, &object, &nonempty_layers, gap_extra_above, gap_extra_below, gap_xy_scaled](const tbb::blocked_range<size_t>& range) {
            size_t idx_object_layer_overlapping = size_t(-1);

            auto is_layers_overlap = [](const SupportGeneratorLayer& support_layer, const Layer& object_layer, coordf_t bridging_height = 0.f) -> bool {
                if (std::abs(support_layer.print_z - object_layer.print_z) < EPSILON)
                    return true;

                coordf_t object_lh = bridging_height > EPSILON ? bridging_height : object_layer.height;
                if (support_layer.print_z < object_layer.print_z && support_layer.print_z > object_layer.print_z - object_lh)
                    return true;

                if (support_layer.print_z > object_layer.print_z && support_layer.bottom_z < object_layer.print_z - EPSILON)
                    return true;

                return false;
            };
            for (size_t idx_layer = range.begin(); idx_layer < range.end(); ++ idx_layer) {
                SupportGeneratorLayer &support_layer = *nonempty_layers[idx_layer];
                // BOOST_LOG_TRIVIAL(trace) << "Support generator - trim_support_layers_by_object - trimmming non-empty layer " << idx_layer << " of " << nonempty_layers.size();
                assert(! support_layer.polygons.empty() && support_layer.print_z >= m_slicing_params.raft_contact_top_z + EPSILON);
                // Find the overlapping object layers including the extra above / below gap.
                coordf_t z_threshold = support_layer.bottom_print_z() - gap_extra_below + EPSILON;
                idx_object_layer_overlapping = Layer::idx_higher_or_equal(
                    object.layers().begin(), object.layers().end(), idx_object_layer_overlapping,
                    [z_threshold](const Layer *layer){ return layer->print_z >= z_threshold; });
                // Collect all the object layers intersecting with this layer.
                Polygons polygons_trimming;
                size_t i = idx_object_layer_overlapping;
                for (; i < object.layers().size(); ++ i) {
                    const Layer &object_layer = *object.layers()[i];
                    if (object_layer.bottom_z() > support_layer.print_z + gap_extra_above - EPSILON)
                        break;

                    // Skip the object layer directly supported by this top contact layer: its lslices
                    // cover the overhang itself, so trimming by it would cut away the contact area.
                    // With variable layer heights the synchronised gap is shorter than the configured
                    // gap, so this layer used to fall inside the trimming window and removed ~80% of
                    // the contact surface.
                    if (support_layer.layer_type == SupporLayerType::TopContact &&
                        i == support_layer.idx_object_layer_above)
                        continue;

                    bool is_overlap = is_layers_overlap(support_layer, object_layer);
                    for (const ExPolygon& expoly : object_layer.lslices) {
                        // BBS
                        bool is_sharptail = !intersection_ex({ expoly }, object_layer.sharp_tails).empty();
                        coordf_t trimming_offset = is_sharptail ? scale_(sharp_tail_xy_gap) :
                                                   is_overlap ? gap_xy_scaled :
                                                   scale_(no_overlap_xy_gap);
                        polygons_append(polygons_trimming, offset({ expoly }, trimming_offset, SUPPORT_SURFACES_OFFSET_PARAMETERS));
                    }
                    // NEOTKO_XOBJ_TAG s225 A3 — trim the classic/grid support by the OTHER
                    // objects too (their body + already-generated support), mapped by the
                    // same object-layer index i. Empty when PerObject Support is off.
                    if (i < m_neighbor_occupancy.size() && !m_neighbor_occupancy[i].empty())
                        polygons_append(polygons_trimming, offset(m_neighbor_occupancy[i], gap_xy_scaled, SUPPORT_SURFACES_OFFSET_PARAMETERS));
                }
                if (! m_slicing_params.soluble_interface && m_object_config->thick_bridges) {
                    // Collect all bottom surfaces, which will be extruded with a bridging flow.
                    for (; i < object.layers().size(); ++ i) {
                        const Layer &object_layer = *object.layers()[i];
                        bool some_region_overlaps = false;
                        for (LayerRegion *region : object_layer.regions()) {
                            coordf_t bridging_height = region->region().bridging_height_avg(*m_print_config);
                            if (object_layer.print_z - bridging_height > support_layer.print_z + gap_extra_above - EPSILON)
                                break;
                            some_region_overlaps = true;

                            bool is_overlap = is_layers_overlap(support_layer, object_layer, bridging_height);
                            coordf_t trimming_offset = is_overlap ? gap_xy_scaled : scale_(no_overlap_xy_gap);
                            polygons_append(polygons_trimming, 
                                offset(region->fill_surfaces.filter_by_type(stBottomBridge), trimming_offset, SUPPORT_SURFACES_OFFSET_PARAMETERS));
                            if (region->region().config().detect_overhang_wall.value)
                                // Add bridging perimeters.
                                SupportMaterialInternal::collect_bridging_perimeter_areas(region->perimeters, gap_xy_scaled, polygons_trimming);
                        }
                        if (! some_region_overlaps)
                            break;
                    }
                }

                // $layer->slices contains the full shape of layer, thus including
                // perimeter's width. $support contains the full shape of support
                // material, thus including the width of its foremost extrusion.
                // We leave a gap equal to a full extrusion width.
                support_layer.polygons = diff(support_layer.polygons, polygons_trimming);
            }
        });
    BOOST_LOG_TRIVIAL(debug) << "PrintObjectSupportMaterial::trim_support_layers_by_object() in parallel - end";
}

/*
void PrintObjectSupportMaterial::clip_by_pillars(
    const PrintObject   &object,
    LayersPtr           &bottom_contacts,
    LayersPtr           &top_contacts,
    LayersPtr           &intermediate_contacts);

{
    // this prevents supplying an empty point set to BoundingBox constructor
    if (top_contacts.empty())
        return;

    coord_t pillar_size    = scale_(PILLAR_SIZE);
    coord_t pillar_spacing = scale_(PILLAR_SPACING);
    
    // A regular grid of pillars, filling the 2D bounding box.
    Polygons grid;
    {
        // Rectangle with a side of 2.5x2.5mm.
        Polygon pillar;
        pillar.points.push_back(Point(0, 0));
        pillar.points.push_back(Point(pillar_size, 0));
        pillar.points.push_back(Point(pillar_size, pillar_size));
        pillar.points.push_back(Point(0, pillar_size));
        
        // 2D bounding box of the projection of all contact polygons.
        BoundingBox bbox;
        for (LayersPtr::const_iterator it = top_contacts.begin(); it != top_contacts.end(); ++ it)
            bbox.merge(get_extents((*it)->polygons));
        grid.reserve(size_t(ceil(bb.size()(0) / pillar_spacing)) * size_t(ceil(bb.size()(1) / pillar_spacing)));
        for (coord_t x = bb.min(0); x <= bb.max(0) - pillar_size; x += pillar_spacing) {
            for (coord_t y = bb.min(1); y <= bb.max(1) - pillar_size; y += pillar_spacing) {
                grid.push_back(pillar);
                for (size_t i = 0; i < pillar.points.size(); ++ i)
                    grid.back().points[i].translate(Point(x, y));
            }
        }
    }
    
    // add pillars to every layer
    for my $i (0..n_support_z) {
        $shape->[$i] = [ @$grid ];
    }
    
    // build capitals
    for my $i (0..n_support_z) {
        my $z = $support_z->[$i];
        
        my $capitals = intersection(
            $grid,
            $contact->{$z} // [],
        );
        
        // work on one pillar at time (if any) to prevent the capitals from being merged
        // but store the contact area supported by the capital because we need to make 
        // sure nothing is left
        my $contact_supported_by_capitals = [];
        foreach my $capital (@$capitals) {
            // enlarge capital tops
            $capital = offset([$capital], +($pillar_spacing - $pillar_size)/2);
            push @$contact_supported_by_capitals, @$capital;
            
            for (my $j = $i-1; $j >= 0; $j--) {
                my $jz = $support_z->[$j];
                $capital = offset($capital, -$self->interface_flow->scaled_width/2);
                last if !@$capitals;
                push @{ $shape->[$j] }, @$capital;
            }
        }
        
        // Capitals will not generally cover the whole contact area because there will be
        // remainders. For now we handle this situation by projecting such unsupported
        // areas to the ground, just like we would do with a normal support.
        my $contact_not_supported_by_capitals = diff(
            $contact->{$z} // [],
            $contact_supported_by_capitals,
        );
        if (@$contact_not_supported_by_capitals) {
            for (my $j = $i-1; $j >= 0; $j--) {
                push @{ $shape->[$j] }, @$contact_not_supported_by_capitals;
            }
        }
    }
}

sub clip_with_shape {
    my ($self, $support, $shape) = @_;
    
    foreach my $i (keys %$support) {
        // don't clip bottom layer with shape so that we 
        // can generate a continuous base flange 
        // also don't clip raft layers
        next if $i == 0;
        next if $i < $self->object_config->raft_layers;
        $support->{$i} = intersection(
            $support->{$i},
            $shape->[$i],
        );
    }
}
*/

} // namespace Slic3r
