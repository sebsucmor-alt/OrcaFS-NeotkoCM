// NEOTKO_SUPPORTZONES_TAG s284 — F1. See SupportZoneProbe.hpp for the design notes.

#include "SupportZoneProbe.hpp"

#include "../../AABBTreeIndirect.hpp"
#include "../../Model.hpp"
#include "../../TriangleMesh.hpp"
#include "../../NeoDebug.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <memory>
#include <mutex>
#include <sstream>

// Same pattern as the corridor of F0: an existing NeoDebug channel, never BOOST_LOG_TRIVIAL.
// Read it with:  ORCA_DEBUG_WAVESUPPORT=1  ->  /tmp/neotko_wavesupport.log
#define ZONEPROBE_LOG(body)                                                       \
    do {                                                                          \
        if (Slic3r::NeoDebug::enabled(Slic3r::NeoDebug::WAVESUPPORT)) {           \
            std::ostringstream _ndbg_;                                            \
            _ndbg_ << std::fixed << std::setprecision(3) << body;                 \
            Slic3r::NeoDebug::write(Slic3r::NeoDebug::WAVESUPPORT, _ndbg_.str()); \
        }                                                                         \
    } while (0)

namespace Slic3r {
namespace SupportZones {

// A facet counts as downward-facing below this normal Z. Deliberately NOT the support threshold
// angle: this is a render/warning filter, and anything that leans downward at all can be caught by
// a support column. Being generous here keeps the warning conservative — it only fires when there
// is genuinely nothing pointing down.
static constexpr float DOWNWARD_NORMAL_Z_MAX = -0.02f;

// Guard rails for the grid step. A 10 mm pillar resolution on a 4 mm block would sample nothing and
// report a false sterile; a 0.1 mm one on a 200 mm block would cost millions of rays for a picture
// nobody can see anyway.
static constexpr int   GRID_MIN_CELLS_PER_AXIS = 8;   // 24dic: eran 3; con 3x3 una punta fina salía «sterile»
static constexpr int   GRID_MAX_CELLS_PER_AXIS = 160;

// 🔑 s286b — el mapa de huecos tiene su propio techo, y mucho más alto. El de arriba está pensado
// para un BLOQUE, donde 160 celdas por eje sobran; el mapa cubre el objeto ENTERO y ahí 160 celdas
// convierten cualquier pieza mediana en un tablero de ajedrez, y el deslizador de detalle no
// serviría de nada porque este clamp lo comería. Sigue habiendo techo: sin él, un paso de 0,1 mm
// en una pieza de 200 son cuatro millones de rayos por zona.
static constexpr int   COVERAGE_MAX_CELLS_PER_AXIS = 600;

namespace {

// Object-local geometry of the model parts, plus its AABB tree.
struct MeshAndTree
{
    indexed_triangle_set its;
    AABBTreeIndirect::Tree3f tree;
    bool empty() const { return its.indices.empty(); }
};

MeshAndTree collect(const ModelObject &object, bool model_parts, const ModelVolume *only, const Transform3d &orient)
{
    MeshAndTree out;
    for (const ModelVolume *v : object.volumes) {
        if (only != nullptr) {
            if (v != only)
                continue;
        } else if (! (model_parts && v->is_model_part()))
            continue;
        indexed_triangle_set part = v->mesh().its;
        if (part.indices.empty())
            continue;
        // s343 — la orientación de la instancia DELANTE del volumen: el rayo +Z y el filtro de
        // normal tienen que medir el abajo del MUNDO, no el del objeto.
        its_transform(part, orient * v->get_matrix());
        its_merge(out.its, part);
    }
    if (! out.its.indices.empty())
        out.tree = AABBTreeIndirect::build_aabb_tree_over_indexed_triangle_set(out.its.vertices, out.its.indices);
    return out;
}

// NEOTKO_SUPPORTZONES_TAG 24dic — LA PIEZA SE PREPARA UNA VEZ, NO UNA POR ZONA.
//
// 🚨 Medido en la app con 914.000 triángulos: crear un pilar con 11 zonas congelaba 4 s, y casi todo
// eran 24 llamadas a `probe_zone()`, cada una copiando la pieza entera y levantando su árbol (0,15 s).
// La pieza no cambia de una zona a otra, así que se guarda la última preparada. Con esto la misma
// cuenta para 20 zonas pasa de 5,5 s a 0,14 s la primera vez y a menos de 1 ms después.
//
// 🔑 La clave es `PartsKey` (en la cabecera): identidad de cada malla, matriz y una huella del contenido.
// Se guardan pocas: lo normal es un objeto, y cada entrada retiene una copia de la pieza.
std::shared_ptr<const MeshAndTree> prepared_parts(const ModelObject &object, const Transform3d &orient)
{
    static std::mutex                                                               mtx;
    static std::vector<std::pair<PartsKey, std::shared_ptr<const MeshAndTree>>>     cache;   // la más reciente, al final
    static constexpr size_t                                                         CACHE_MAX = 3;

    PartsKey key = parts_key(object, orient);

    std::lock_guard<std::mutex> lock(mtx);
    for (size_t i = 0; i < cache.size(); ++ i)
        if (cache[i].first == key) {
            std::rotate(cache.begin() + i, cache.begin() + i + 1, cache.end());
            return cache.back().second;
        }
    auto made = std::make_shared<const MeshAndTree>(collect(object, true, nullptr, orient));
    if (cache.size() >= CACHE_MAX)
        cache.erase(cache.begin());
    cache.emplace_back(std::move(key), made);
    return made;
}

Vec3f facet_normal(const indexed_triangle_set &its, int face_id);

// NEOTKO_SUPPORTZONES_TAG 24dic — los tramos de la vertical que caen dentro de la zona.
//
// 🚨 Antes se emparejaban los cortes de dos en dos. Una zona Choose es varias piezas que se solapan
// (cabeza en franjas, tocones), y ahí las parejas se cruzan; y una muestra que cae justo sobre una
// arista cuenta doble. De ahí salía «catches nothing» en zonas que sí cogían. Ahora se cuenta lo que
// entra y lo que sale, que da lo mismo en un bloque simple y acierta cuando se solapan.
void zone_intervals(const indexed_triangle_set &its, const std::vector<igl::Hit> &hits, double ray_z0,
                    std::vector<std::pair<double, double>> &out)
{
    out.clear();
    int    depth = 0;
    double z_in  = 0.;
    for (const igl::Hit &h : hits) {   // vienen ordenados de abajo arriba
        const float nz = facet_normal(its, h.id).z();
        if (nz == 0.f)
            continue;
        const double z = ray_z0 + double(h.t);
        if (nz < 0.f) {
            if (depth ++ == 0)
                z_in = z;
        } else if (depth > 0 && -- depth == 0)
            out.emplace_back(z_in, z);
    }
}

Vec3f facet_normal(const indexed_triangle_set &its, int face_id)
{
    const auto  &f = its.indices[face_id];
    const auto  &a = its.vertices[f(0)];
    const auto  &b = its.vertices[f(1)];
    const auto  &c = its.vertices[f(2)];
    const Vec3f  n = (b - a).cross(c - a);
    const float  l = n.norm();
    return (l > 0.f) ? Vec3f(n / l) : Vec3f(0.f, 0.f, 0.f);
}

} // namespace

PartsKey parts_key(const ModelObject &object, const Transform3d &orient)
{
    PartsKey key;
    for (const ModelVolume *v : object.volumes) {
        if (! v->is_model_part())
            continue;
        PartsKey::Part p;
        p.mesh  = v->mesh_ptr();
        p.trafo = orient * v->get_matrix();
        // Hay sitios que mueven los vértices de la malla sin cambiarla de puntero (centrar, escalar al
        // crear). Unos cuantos vértices repartidos bastan para notarlo.
        const indexed_triangle_set &its = v->mesh().its;
        p.n_tris = its.indices.size();
        const size_t n = its.vertices.size();
        p.stamp.reserve(9);
        for (size_t k = 0; n > 0 && k <= 8; ++ k)
            p.stamp.emplace_back(its.vertices[(n - 1) * k / 8]);
        key.parts.emplace_back(std::move(p));
    }
    return key;
}

bool PartsKey::operator==(const PartsKey &o) const
{
    if (parts.size() != o.parts.size())
        return false;
    for (size_t i = 0; i < parts.size(); ++ i) {
        const Part &a = parts[i], &b = o.parts[i];
        if (a.mesh != b.mesh || a.n_tris != b.n_tris || a.stamp != b.stamp || ! a.trafo.isApprox(b.trafo, 1e-9))
            return false;
    }
    return true;
}

ZoneProbe probe_zone(const ModelObject &object, const ModelVolume &enforcer, float grid_step_mm,
                     const Transform3d &orient)
{
    ZoneProbe probe;

    const MeshAndTree zone = collect(object, false, &enforcer, orient);
    if (zone.empty())
        return probe;
    const std::shared_ptr<const MeshAndTree> parts_ptr = prepared_parts(object, orient);
    const MeshAndTree &parts = *parts_ptr;
    if (parts.empty())
        return probe;

    // Zone bounding box in the object-local frame.
    Vec3f bb_min = zone.its.vertices.front();
    Vec3f bb_max = bb_min;
    for (const auto &v : zone.its.vertices) {
        bb_min = bb_min.cwiseMin(v);
        bb_max = bb_max.cwiseMax(v);
    }
    const Vec3f size = bb_max - bb_min;
    if (size.x() <= 0.f || size.y() <= 0.f)
        return probe;

    // Clamp the step so a block always gets a usable number of samples in both axes.
    const float span = std::max(size.x(), size.y());
    float step = (grid_step_mm > 0.f) ? grid_step_mm : 2.f;
    step = std::min(step, span / float(GRID_MIN_CELLS_PER_AXIS));
    step = std::max(step, span / float(GRID_MAX_CELLS_PER_AXIS));
    probe.grid_step_mm = step;

    // Cast from below everything so the interval parity of the zone ray is unambiguous.
    float parts_min_z = parts.its.vertices.front().z();
    for (const auto &v : parts.its.vertices)
        parts_min_z = std::min(parts_min_z, v.z());
    const double ray_z0 = double(std::min(bb_min.z(), parts_min_z)) - 1.;
    // ⚠️ The ray-triangle test inside AABBTreeIndirect is SFINAE-gated on Scalar == double (see
    // intersect_triangle there), so the ray has to be double even though the mesh is float.
    const Vec3d  dir(0., 0., 1.);

    std::vector<igl::Hit> hits_zone;
    std::vector<igl::Hit> hits_parts;
    std::vector<std::pair<double, double>> spans;
    // Half a cell in, so the samples sit at cell centres and a block edge never lands exactly on a
    // ray — grazing a boundary facet is the one case where the parity test is fragile.
    // 24dic — un pelo fuera del centro exacto, y distinto en cada eje: una zona redonda tiene vértices
    // y aristas justo en el centro y en los ejes, y una muestra encima de una arista cuenta doble.
    for (float y = bb_min.y() + 0.4713f * step; y < bb_max.y(); y += step) {
        for (float x = bb_min.x() + 0.5237f * step; x < bb_max.x(); x += step) {
            const Vec3d origin(double(x), double(y), ray_z0);

            hits_zone.clear();
            if (! AABBTreeIndirect::intersect_ray_all_hits(zone.its.vertices, zone.its.indices, zone.tree, origin, dir, hits_zone))
                continue;
            zone_intervals(zone.its, hits_zone, ray_z0, spans);
            if (spans.empty())
                continue;
            ++ probe.cells_inside_zone;

            hits_parts.clear();
            if (! AABBTreeIndirect::intersect_ray_all_hits(parts.its.vertices, parts.its.indices, parts.tree, origin, dir, hits_parts))
                continue;

            for (const igl::Hit &hit : hits_parts) {
                const Vec3f n = facet_normal(parts.its, hit.id);
                // 🚨 Render/warning filter only. What NEEDS support is still detect_overhangs().
                if (n.z() >= DOWNWARD_NORMAL_Z_MAX)
                    continue;
                const double z = ray_z0 + double(hit.t);
                bool inside = false;
                for (const auto &[z_in, z_out] : spans)
                    if (z >= z_in && z <= z_out) {
                        inside = true;
                        break;
                    }
                if (inside)
                    probe.lit.push_back({ Vec3f(x, y, float(z)), n });
            }
        }
    }

    ZONEPROBE_LOG("[ZONEPROBE] zone='" << enforcer.name << "' step=" << probe.grid_step_mm << "mm"
        << " cells_in_zone=" << probe.cells_inside_zone
        << " lit=" << probe.lit.size()
        << (probe.sterile() ? "  ← STERILE (this zone will produce nothing)" : ""));
    return probe;
}

CoverageProbe probe_object_coverage(const ModelObject &object, float grid_step_mm, float max_normal_z,
                                    const Transform3d &orient)
{
    CoverageProbe probe;

    const std::shared_ptr<const MeshAndTree> parts_ptr = prepared_parts(object, orient);
    const MeshAndTree &parts = *parts_ptr;
    if (parts.empty())
        return probe;

    // Un árbol POR ZONA, no uno solo con todas fundidas: la prueba de "dentro" es por paridad de
    // entradas/salidas, y dos bloques que se solapan intercalan sus pares y rompen la paridad. Con
    // un árbol por zona cada uno responde por sí mismo y el solape deja de importar. Las zonas son
    // pocas, así que el coste es el mismo.
    std::vector<MeshAndTree> zones;
    for (const ModelVolume *v : object.volumes)
        if (v->is_support_enforcer()) {
            MeshAndTree z = collect(object, false, v, orient);
            if (! z.empty())
                zones.emplace_back(std::move(z));
        }

    Vec3f bb_min = parts.its.vertices.front();
    Vec3f bb_max = bb_min;
    for (const auto &v : parts.its.vertices) {
        bb_min = bb_min.cwiseMin(v);
        bb_max = bb_max.cwiseMax(v);
    }
    const Vec3f size = bb_max - bb_min;
    if (size.x() <= 0.f || size.y() <= 0.f)
        return probe;

    const float span = std::max(size.x(), size.y());
    float step = (grid_step_mm > 0.f) ? grid_step_mm : 2.f;
    step = std::min(step, span / float(GRID_MIN_CELLS_PER_AXIS));
    step = std::max(step, span / float(COVERAGE_MAX_CELLS_PER_AXIS));
    probe.grid_step_mm = step;

    const double ray_z0 = double(bb_min.z()) - 1.;
    const Vec3d  dir(0., 0., 1.);

    std::vector<igl::Hit> hits_parts;
    std::vector<igl::Hit> hits_zone;
    std::vector<std::pair<double, double>> spans;
    // 24dic — un pelo fuera del centro exacto, y distinto en cada eje: una zona redonda tiene vértices
    // y aristas justo en el centro y en los ejes, y una muestra encima de una arista cuenta doble.
    for (float y = bb_min.y() + 0.4713f * step; y < bb_max.y(); y += step) {
        for (float x = bb_min.x() + 0.5237f * step; x < bb_max.x(); x += step) {
            const Vec3d origin(double(x), double(y), ray_z0);
            hits_parts.clear();
            if (! AABBTreeIndirect::intersect_ray_all_hits(parts.its.vertices, parts.its.indices, parts.tree, origin, dir, hits_parts))
                continue;
            ++ probe.cells;

            for (const igl::Hit &hit : hits_parts) {
                const Vec3f n = facet_normal(parts.its, hit.id);
                // 🚨 Filtro de RENDER. Lo que necesita soporte lo decide detect_overhangs().
                if (n.z() >= DOWNWARD_NORMAL_Z_MAX || n.z() > max_normal_z)
                    continue;
                const double z = ray_z0 + double(hit.t);

                bool inside_any = false;
                for (const MeshAndTree &zone : zones) {
                    hits_zone.clear();
                    if (! AABBTreeIndirect::intersect_ray_all_hits(zone.its.vertices, zone.its.indices, zone.tree, origin, dir, hits_zone))
                        continue;
                    zone_intervals(zone.its, hits_zone, ray_z0, spans);
                    for (const auto &[z_in, z_out] : spans)
                        if (z >= z_in && z <= z_out) {
                            inside_any = true;
                            break;
                        }
                    if (inside_any)
                        break;
                }
                (inside_any ? probe.covered : probe.uncovered).push_back({ Vec3f(x, y, float(z)), n });
            }
        }
    }

    ZONEPROBE_LOG("[ZONEPROBE] coverage step=" << probe.grid_step_mm << "mm"
        << " celdas=" << probe.cells
        << " cogido=" << probe.covered.size()
        << " sin_coger=" << probe.uncovered.size()
        << "  (render only — quien decide sigue siendo detect_overhangs)");
    return probe;
}

std::vector<const ModelVolume*> sterile_zones(const ModelObject &object, float grid_step_mm,
                                              const Transform3d &orient)
{
    std::vector<const ModelVolume*> sterile;
    for (const ModelVolume *v : object.volumes)
        if (v->is_support_enforcer() && probe_zone(object, *v, grid_step_mm, orient).sterile())
            sterile.push_back(v);
    return sterile;
}

double corridor_reach_mm(double height_mm, double layer_height_mm, double support_line_width_mm)
{
    if (height_mm <= 0. || layer_height_mm <= 0. || support_line_width_mm <= 0.)
        return 0.;
    // One step per layer crossed. Deliberately NOT a closed-form angle: the engine really does
    // clamp per layer, so the reach is a count of steps and the two stay identical by construction.
    const double layers = height_mm / layer_height_mm;
    return layers * corridor_step_mm(support_line_width_mm);
}

} // namespace SupportZones
} // namespace Slic3r
