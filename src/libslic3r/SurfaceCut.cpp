// NEOTKO_SURFACECUT_TAG (22-dic-2026) — see SurfaceCut.hpp and docs/WIP/SURFACE_CUT.md.
#include "SurfaceCut.hpp"
#include "SurfaceCutCore.hpp"

#include "AABBMesh.hpp"
#include "NeoDebug.hpp"
#include "PaintClay.hpp"
#include "PaintTransfer.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <sstream>
#include <unordered_map>

namespace Slic3r {
namespace NeoCut {

namespace {

corte::V3 v3(const Vec3d& p) { return { p.x(), p.y(), p.z() }; }
Vec3d     vd(const corte::V3& p) { return Vec3d(p.x, p.y, p.z); }

// A part of the object in real mm, as floats. The engine gets these very numbers, so the facets it leaves alone come
// back bit for bit and their painting can be copied.
indexed_triangle_set part_in_mm(const ModelVolume& v, const Transform3d& to_mm, bool& mirrored)
{
    indexed_triangle_set its = v.mesh().its;
    const Transform3d    m   = to_mm * v.get_matrix();
    for (stl_vertex& p : its.vertices)
        p = (m * p.cast<double>()).cast<float>().eval();
    mirrored = m.matrix().block<3, 3>(0, 0).determinant() < 0.;
    if (mirrored)
        for (stl_triangle_vertex_indices& t : its.indices)
            std::swap(t[1], t[2]);
    return its;
}

struct KeyHash { size_t operator()(const std::array<float, 3>& a) const { uint32_t u[3]; std::memcpy(u, a.data(), 12); return size_t(u[0]) * 73856093u ^ size_t(u[1]) * 19349663u ^ size_t(u[2]) * 83492791u; } };

// Welds each part on its own: two parts that touch stay two shells.
void append_welded(corte::Malla& out, const indexed_triangle_set& its, std::vector<int>& kept)
{
    std::unordered_map<std::array<float, 3>, int, KeyHash> seen;
    seen.reserve(its.vertices.size());
    std::vector<int> id(its.vertices.size());
    for (size_t i = 0; i < its.vertices.size(); ++i) {
        const stl_vertex& p = its.vertices[i];
        const auto r = seen.emplace(std::array<float, 3>{ p.x() + 0.f, p.y() + 0.f, p.z() + 0.f }, int(out.v.size()));
        if (r.second)
            out.v.push_back({ p.x(), p.y(), p.z() });
        id[i] = r.first->second;
    }
    for (size_t f = 0; f < its.indices.size(); ++f) {
        const corte::Tri t{ id[its.indices[f][0]], id[its.indices[f][1]], id[its.indices[f][2]] };
        if (t[0] != t[1] && t[1] != t[2] && t[0] != t[2]) {
            out.f.push_back(t);
            kept.push_back(int(f));
        }
    }
}

indexed_triangle_set to_its(const std::vector<corte::V3>& v, const std::vector<corte::Tri>& f, const Transform3d* t = nullptr)
{
    indexed_triangle_set its;
    its.vertices.reserve(v.size());
    its.indices.reserve(f.size());
    for (const corte::V3& p : v)
        its.vertices.emplace_back((t ? Vec3d(*t * vd(p)) : vd(p)).cast<float>());
    for (const corte::Tri& x : f)
        its.indices.emplace_back(x[0], x[1], x[2]);
    return its;
}

void append_its(indexed_triangle_set& a, const indexed_triangle_set& b)
{
    const int n = int(a.vertices.size());
    a.vertices.insert(a.vertices.end(), b.vertices.begin(), b.vertices.end());
    for (stl_triangle_vertex_indices t : b.indices)
        a.indices.emplace_back(t[0] + n, t[1] + n, t[2] + n);
}

} // namespace

struct Source::Impl
{
    Transform3d               to_mm = Transform3d::Identity();
    indexed_triangle_set      skin;          // object frame; AABBMesh keeps a pointer to it
    std::unique_ptr<AABBMesh> aabb;
    corte::Malla              mesh;          // real mm, every model part
    std::vector<int>          part;          // facet of `mesh` -> position of its volume in the object
    std::unique_ptr<corte::Corte> ready;     // `mesh` with its neighbours, copied for every cut

    corte::Salida run(const std::vector<Curve>& curves, const Joint& all, corte::Corte& c) const
    {
        c = *ready;
        c.arbol.v = &c.base.v;   // the tree points at the mesh it was made with
        c.arbol.f = &c.base.f;
        std::vector<corte::Lazo>     loops;
        std::vector<corte::Conector> con;
        for (size_t i = 0; i < curves.size(); ++i) {
            const Joint& j = curves[i].own ? curves[i].joint : all;
            corte::Lazo  l;
            l.abomba  = j.shape == Shape::Curved ? j.bulge : 0.;
            l.forma   = j.shape == Shape::EasyPrint ? 2 : j.shape == Shape::FlatBase ? 1 : 0;
            l.hondo   = j.depth;
            l.pared   = j.wall;
            l.sube    = j.tilt_up;
            l.lado    = j.tilt_side;
            l.holgura = j.gap;
            for (const PaintSurfaceSample& s : paint_surface_curve(*aabb, curves[i].path))
                l.pts.push_back(v3(to_mm * s.p));
            loops.push_back(std::move(l));
            if (j.connector == Connector::None)
                continue;
            corte::Conector k;
            k.lazo    = int(i);
            k.tipo    = j.connector == Connector::Pin || j.connector == Connector::Snap ? 0 :
                        j.connector == Connector::FlippedPin || j.connector == Connector::FlippedSnap ? 1 : 2;
            k.clic    = clicks(j.connector);
            k.fijo    = j.permanent;
            k.fuerza  = j.strength;
            k.grueso  = j.thickness;
            k.lados   = j.sides;
            k.radio   = 0.5 * j.size;
            k.alto    = j.length;
            k.holgura = j.clearance;
            if (j.connector == Connector::Magnet) {
                k.iman    = true;
                k.guia    = j.guide_pin;
                k.radio   = 0.5 * j.magnet_d;
                k.alto    = j.magnet_h;
                k.holgura = j.magnet_clearance;
            }
            if (curves[i].by_hand) {
                for (const Vec3d& p : curves[i].sites) {
                    k.puesto = true;
                    k.sitio  = v3(to_mm * p);
                    con.push_back(k);
                }
            } else {
                k.cuantos = std::max(0, j.count);
                con.push_back(k);
            }
        }
        return c.corta(loops, con, corte::Opciones());
    }
};

Source::Source(const ModelObject& object, size_t instance) : m(std::make_unique<Impl>())
{
    if (instance < object.instances.size())
        m->to_mm = object.instances[instance]->get_matrix_no_offset();
    for (size_t i = 0; i < object.volumes.size(); ++i) {
        const ModelVolume* v = object.volumes[i];
        if (!v->is_model_part() || v->mesh().empty())
            continue;
        bool             mirrored = false;
        std::vector<int> kept;
        append_welded(m->mesh, part_in_mm(*v, m->to_mm, mirrored), kept);
        m->part.resize(m->mesh.f.size(), int(i));
    }
    const Transform3d back = m->to_mm.inverse();
    m->skin = to_its(m->mesh.v, m->mesh.f, &back);
    if (back.matrix().block<3, 3>(0, 0).determinant() < 0.)
        for (stl_triangle_vertex_indices& t : m->skin.indices)
            std::swap(t[1], t[2]);
    if (!m->mesh.f.empty()) {
        m->aabb  = std::make_unique<AABBMesh>(m->skin);
        m->ready = std::make_unique<corte::Corte>();
        m->ready->prepara(m->mesh);
    }
}
Source::~Source() = default;
bool               Source::empty() const { return m->ready == nullptr; }
const AABBMesh&    Source::aabb() const { return *m->aabb; }
const Transform3d& Source::to_mm() const { return m->to_mm; }

PaintSurfacePath Source::ring(const Vec3d& o, const Vec3d& n, const Vec3d& near_to, std::string& error) const
{
    PaintSurfacePath path;
    path.closed = true;
    if (empty())
        return path;
    // A plane goes through the scale of the instance by three of its points.
    const Vec3d a = n.unitOrthogonal(), b = n.cross(a).normalized();
    const Vec3d O = m->to_mm * o, N = (m->to_mm.linear() * a).cross(m->to_mm.linear() * b).normalized(), Q = m->to_mm * near_to;
    const corte::Malla& M = m->mesh;
    int    face = -1;
    double best = 1e300;
    for (size_t f = 0; f < M.f.size(); ++f) {
        const corte::Tri& t = M.f[f];
        const bool s0 = N.dot(vd(M.v[t[0]]) - O) > 0., s1 = N.dot(vd(M.v[t[1]]) - O) > 0., s2 = N.dot(vd(M.v[t[2]]) - O) > 0.;
        if (s0 == s1 && s1 == s2)
            continue;
        const double d = (vd(corte::Arbol::enTri(v3(Q), M.v[t[0]], M.v[t[1]], M.v[t[2]])) - Q).squaredNorm();
        if (d < best) { best = d; face = int(f); }
    }
    if (face < 0) {
        error = "The line does not cross the object";
        return path;
    }
    const std::vector<corte::V3> r = corte::anilloPlano(m->ready->r, face, v3(O), v3(N));
    if (r.size() < 3) {
        error = "The mesh is open there: there is no full turn";
        return path;
    }
    double total = 0.;
    for (size_t i = 0; i < r.size(); ++i)
        total += corte::len(r[(i + 1) % r.size()] - r[i]);
    const int         count = std::clamp(int(total / 6.), 8, 32);
    const Transform3d back  = m->to_mm.inverse();
    double            run   = 0.;
    for (size_t i = 0; i < r.size() && int(path.clicks.size()) < count; ++i) {
        while (int(path.clicks.size()) < count && run >= total * double(path.clicks.size()) / count) {
            Vec3d p = back * vd(r[i]), c;
            int   f = -1;
            m->aabb->squared_distance(p, f, c);
            const Vec3d nn = f >= 0 ? Vec3d(m->aabb->normal_by_face_id(f)) : Vec3d::UnitZ();
            PaintSurfaceClick k;
            k.p = { p.x(), p.y(), p.z() };
            k.n = { nn.x(), nn.y(), nn.z() };
            path.clicks.push_back(k);
        }
        run += corte::len(r[(i + 1) % r.size()] - r[i]);
    }
    smooth_handles(path);
    return path;
}

void smooth_handles(PaintSurfacePath& path)
{
    const size_t n = path.clicks.size();
    if (n < 3)
        return;
    auto at = [&](size_t i) { const auto& p = path.clicks[i % n].p; return Vec3d(p[0], p[1], p[2]); };
    for (size_t i = 0; i < n; ++i) {
        const bool  first = !path.closed && i == 0, last = !path.closed && i + 1 == n;
        const Vec3d t = first || last ? Vec3d::Zero() : Vec3d((at(i + 1) - at(i + n - 1)) / 6.);   // Catmull-Rom as Bezier handles
        PaintSurfaceClick& c = path.clicks[i];
        c.out = { t.x(), t.y(), t.z() };
        c.in  = { -t.x(), -t.y(), -t.z() };
    }
}

Preview Source::preview(const std::vector<Curve>& curves, const Joint& all) const
{
    const auto t0 = std::chrono::steady_clock::now();
    Preview    p;
    if (empty() || curves.empty()) {
        p.error = "No closed curve on this object";
        return p;
    }
    corte::Corte  c;
    corte::Salida s    = m->run(curves, all, c);
    const Transform3d back = m->to_mm.inverse();
    p.ok    = s.ok;
    p.error = s.error;
    for (const corte::Aviso& a : s.avisos) {
        Warning w;
        w.text    = a.que;
        w.curve   = a.lazo;
        w.serious = a.grave;
        const size_t step = std::max<size_t>(1, a.donde.size() / 300);
        for (size_t i = 0; i < a.donde.size(); i += step)
            w.where.push_back(back * vd(a.donde[i]));
        p.warnings.push_back(std::move(w));
    }
    for (const corte::Tapa& t : s.tapas) {
        p.cap_facets.push_back(int(t.f.size()));
        append_its(p.caps, to_its(t.v, t.f, &back));
        for (const corte::Conector& k : t.con) {
            const corte::Malla pin = corte::Corte::enSitio(t, k);
            append_its(p.pins, to_its(pin.v, pin.f, &back));
        }
    }
    for (const corte::Puesto& q : s.puestos)
        p.sites.push_back({ q.lazo, back * vd(q.p), q.vale, q.flexion, 2. * q.radio, q.alto });
    for (const corte::Tapa& t : s.tapas)
        p.bases.push_back({ t.plana, t.hondo, t.pared, t.sube, t.lado, t.apoyo });
    for (const corte::Pieza& q : s.piezas) {
        const corte::Medida d = corte::mide(q.m);
        p.volumes.push_back(d.volumen);
        p.open_edges += size_t(d.abiertas);
        p.laid += q.tumba;
        p.support += corte::apoyo(q.m, q.tumba ? q.abajo : corte::V3{ 0, 0, -1 }).voladizo;
    }
    if (p.ok && p.open_edges > size_t(c.abiertas)) {   // a badly joined mesh: say it here, not when cutting
        Warning w;
        w.text    = "a piece would come out open: the mesh is not well joined there. Repair it, or move the curve";
        w.serious = true;
        p.warnings.push_back(std::move(w));
    }
    p.ms = int(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count());
    return p;
}

bool cut(const ModelObject& object, size_t instance, const std::vector<Curve>& curves, const Joint& all, bool as_parts,
         bool lay_apart, bool lay_flat, Model& out, std::string& error)
{
    const auto t0 = std::chrono::steady_clock::now();
    if (instance >= object.instances.size() || curves.empty()) {
        error = "No closed curve on this object";
        return false;
    }
    // A copy, like Orca's Cut: clone_for_cut() and the painting are read from it and the plater's object is not touched.
    Model        tmp;
    ModelObject* mo = tmp.add_object(object);
    const Source source(*mo, instance);
    if (source.empty()) {
        error = "This object has no solid part";
        return false;
    }
    corte::Corte  c;
    corte::Salida s = source.m->run(curves, all, c);
    if (!s.ok || s.piezas.size() < 2) {
        error = s.error.empty() ? "The curves do not separate the object" : s.error;
        return false;
    }
    for (const corte::Aviso& a : s.avisos)
        if (a.grave) {
            error = a.que;
            return false;
        }
    size_t open = 0;
    for (const corte::Pieza& p : s.piezas)
        open += size_t(corte::mide(p.m).abiertas);
    if (open > size_t(c.abiertas)) {   // never seen; an open piece must not reach the plate
        error = "a piece would come out open: the mesh is not well joined there. Repair it, or move the curve";
        return false;
    }

    const Transform3d to_mm = source.to_mm(), back = to_mm.inverse();
    // Which volume each loose shell of the mesh came from: the caps say their shell, not a facet.
    std::vector<int> shell_part(size_t(std::max(1, c.ncapas)), -1);
    for (size_t f = 0; f < c.capa.size(); ++f)
        shell_part[size_t(c.capa[f])] = source.m->part[f];

    // What the painting is read from, once per painted volume.
    struct Paint { std::unique_ptr<PaintTransfer::Transfer> transfer; std::unique_ptr<PaintTransfer::FacetMatcher> matcher; indexed_triangle_set its; };
    std::vector<Paint> paint(mo->volumes.size());
    for (size_t i = 0; i < mo->volumes.size(); ++i) {
        const ModelVolume* v = mo->volumes[i];
        if (!v->is_model_part() || !PaintTransfer::has_painting(*v))
            continue;
        PaintTransfer::Source src;
        src.volume   = v;
        src.to_world = to_mm * v->get_matrix();
        src.filament = PaintTransfer::effective_filament(*v);
        paint[i].transfer = std::make_unique<PaintTransfer::Transfer>(std::vector<PaintTransfer::Source>{ src });
        bool mirrored = false;
        paint[i].its  = part_in_mm(*v, to_mm, mirrored);
        if (!mirrored)   // mirroring turns the corners round: then every facet is looked up again
            paint[i].matcher = std::make_unique<PaintTransfer::FacetMatcher>(paint[i].its);
    }

    // The instances keep their place; what they did to the shape is in the meshes now.
    auto place = [&](ModelObject& o, const Vec3d& shift, const Matrix3d* flat = nullptr) {
        for (size_t i = 0; i < o.instances.size() && i < mo->instances.size(); ++i) {
            const ModelInstance* src = mo->instances[i];
            Transform3d t = Transform3d::Identity();
            t.linear()      = src->get_matrix_no_offset().linear() * back.linear();
            t.translation() = src->get_offset() + shift;
            if (i == instance)
                t.linear().setIdentity();
            if (flat != nullptr)   // laid on its base: every copy, whatever way it was turned
                t.linear() = *flat;
            o.instances[i]->set_transformation(Geometry::Transformation(t));
        }
    };
    std::vector<ModelObject*> made;
    std::string stem = object.name;   // "cow.stl" -> "cow_1", not "cow.stl_1"
    if (const size_t dot = stem.rfind('.'); dot != std::string::npos && dot > 0 && stem.size() - dot <= 5)
        stem.resize(dot);
    auto new_object = [&](const std::string& name) {
        ModelObject* o = nullptr;
        mo->clone_for_cut(&o);
        o->name = name;
        tmp.objects.push_back(o);   // freed with `tmp`; `out` gets a copy when all of it is done
        made.push_back(o);
        return o;
    };

    size_t      copied = 0, looked = 0;
    ModelObject* together = as_parts ? new_object(object.name) : nullptr;
    double       row      = 0.;
    for (size_t p = 0; p < s.piezas.size(); ++p) {
        const corte::Pieza& piece = s.piezas[p];
        ModelObject* o = as_parts ? together : new_object(stem + "_" + std::to_string(p + 1));
        std::vector<indexed_triangle_set> its(mo->volumes.size());
        std::vector<std::vector<char>>    cap(mo->volumes.size());
        std::vector<std::unordered_map<int, int>> ids(mo->volumes.size());
        BoundingBoxf3 box;
        for (size_t f = 0; f < piece.m.f.size(); ++f) {
            const int from = piece.orig[f], part = from >= 0 ? source.m->part[size_t(from)] : shell_part[size_t(-1 - from)];
            if (part < 0)
                continue;
            stl_triangle_vertex_indices t;
            for (int k = 0; k < 3; ++k) {
                const int  x = piece.m.f[f][size_t(k)];
                const auto r = ids[size_t(part)].emplace(x, int(its[size_t(part)].vertices.size()));
                if (r.second) {
                    its[size_t(part)].vertices.emplace_back(vd(piece.m.v[size_t(x)]).cast<float>());
                    box.merge(vd(piece.m.v[size_t(x)]));
                }
                t[k] = r.first->second;
            }
            its[size_t(part)].indices.push_back(t);
            cap[size_t(part)].push_back(from < 0);
        }
        for (size_t i = 0; i < mo->volumes.size(); ++i) {
            if (its[i].indices.empty())
                continue;
            const ModelVolume* src = mo->volumes[i];
            std::vector<int>   map;
            if (paint[i].transfer) {
                map = paint[i].matcher ? paint[i].matcher->match(its[i]) : std::vector<int>(its[i].indices.size(), -1);
                for (size_t f = 0; f < map.size(); ++f) {
                    if (cap[i][f])
                        map[f] = PaintTransfer::FACET_UNPAINTED;
                    copied += map[f] >= 0;
                    looked += map[f] == -1;
                }
            }
            ModelVolume* v = o->add_volume(TriangleMesh(std::move(its[i])));
            v->set_type(ModelVolumeType::MODEL_PART);
            v->name = (as_parts && src->name == object.name ? stem : src->name) + (as_parts ? "_" + std::to_string(p + 1) : std::string());
            v->config.assign_config(src->config);
            if (const ModelMaterial* mat = src->material(); mat != nullptr)
                v->set_material(src->material_id(), *mat);
            if (paint[i].transfer)
                paint[i].transfer->to(*v, v->get_matrix(), PaintTransfer::effective_filament(*v), &map);
        }
        // Modifiers, negative parts and blockers go whole with every piece they touch.
        for (const ModelVolume* v : mo->volumes) {
            if (v->is_model_part() || (as_parts && p > 0))
                continue;
            const Transform3d   t  = to_mm * v->get_matrix();
            const BoundingBoxf3 vb = v->mesh().transformed_bounding_box(t);
            if (as_parts || (vb.defined && box.defined && vb.min.x() <= box.max.x() && vb.max.x() >= box.min.x() && vb.min.y() <= box.max.y() &&
                             vb.max.y() >= box.min.y() && vb.min.z() <= box.max.z() && vb.max.z() >= box.min.z()))
                o->add_volume(*v)->set_transformation(Geometry::Transformation(t));
        }
        if (!as_parts) {
            Vec3d    shift = Vec3d::Zero();
            Matrix3d turn;
            const bool flat = lay_apart && lay_flat && piece.tumba && box.defined;
            if (flat) {
                turn = Eigen::Quaterniond::FromTwoVectors(vd(piece.abajo), Vec3d(-Vec3d::UnitZ())).toRotationMatrix();
                const Vec3d was = box.center();
                box = BoundingBoxf3();
                for (const corte::V3& v : piece.m.v)
                    box.merge(Vec3d(turn * vd(v)));
                shift.y() = was.y() - box.center().y();
            }
            if (lay_apart && box.defined) {
                if (p == 0)
                    row = box.max.x() + 5.;
                else {
                    shift.x() = row - box.min.x();
                    row += box.size().x() + 5.;
                }
            }
            place(*o, shift, flat ? &turn : nullptr);
            o->invalidate_bounding_box();
        } else if (p + 1 == s.piezas.size()) {
            place(*o, Vec3d::Zero());
            o->invalidate_bounding_box();
        }
        if (!lay_apart && box.defined)
            row = std::max(row, box.max.x() + 5.);
    }
    bool loose_clips = false;
    for (const corte::Tapa& t : s.tapas)
        for (const corte::Conector& k : t.con)
            loose_clips |= k.clic && k.tipo == 2;
    for (size_t i = 0; i < s.clavijas.size(); ++i) {
        indexed_triangle_set its = to_its(s.clavijas[i].v, s.clavijas[i].f);
        const BoundingBoxf3  b   = bounding_box(its);
        ModelObject* o = new_object((loose_clips ? "Clip_" : "Dowel_") + std::to_string(i + 1));
        o->layer_config_ranges.clear();
        o->add_volume(TriangleMesh(std::move(its)))->name = o->name;
        while (o->instances.size() > 1)   // one is enough
            o->delete_instance(o->instances.size() - 1);
        Transform3d t = Transform3d::Identity();
        t.translation() = mo->instances[instance]->get_offset() + Vec3d(row - b.min.x(), 0., 0.);
        row += b.size().x() + 3.;
        o->instances.front()->set_transformation(Geometry::Transformation(t));
        o->invalidate_bounding_box();
    }
    for (const ModelObject* o : made)
        out.add_object(*o);
    if (NeoDebug::enabled(NeoDebug::GRAVITY)) {
        std::ostringstream os;
        os << "SURFACE_CUT obj='" << object.name << "' curves=" << curves.size() << " facets=" << source.m->mesh.f.size()
           << " shells=" << c.ncapas << " pieces=" << s.piezas.size() << " dowels=" << s.clavijas.size() << " open=" << open
           << " (before " << c.abiertas << ") paint_copied=" << copied << " paint_looked_up=" << looked << " ms="
           << std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
        NeoDebug::write(NeoDebug::GRAVITY, os.str());
    }
    return true;
}

} // namespace NeoCut
} // namespace Slic3r
