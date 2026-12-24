// NEOTKO_CLAY_TAG — booleans that think in solids (2_52, 22-dic-2026). Study and measures: reports/MCUT_AUDITORIA.md, part 3.
// mcut takes one closed shell against one closed shell, and says nothing when one is inside the other. Splitting the meshes in loose
// shells and feeding them one by one gave wrong solids in silence: with two parts in #1 a union joined #2 twice, a part inside
// another came out as two skins one over the other, an intersection of the same came out empty, and the wall of an inner cavity was
// cut as if it were a part of its own. Here:
//  1. each mesh becomes solids: outer shells with the cavities that belong to them; solids that overlap are joined first;
//  2. each pair is worked out once, with CGAL: right in every sound case of the bench and 4 times faster than mcut, from 24 triangles
//     to 870,000. mcut only when CGAL refuses (a mesh that crosses itself);
//  3. what comes out has to be closed and to hold a volume that is possible for that operation.
// CGAL counts with GMP: on Apple chips it needs deps/GMP/0002-GMP_apple_x18.patch, or it crashes now and then.
// False = not done (an input that is not closed, or crosses itself): the caller goes on with what it did before.
#include "MeshBoolean.hpp"
#include "NeoDebug.hpp"
#include "TryCatchSignal.hpp"

#include <boost/next_prior.hpp>   // CGAL 5.4 uses boost::prior without it
#include <CGAL/Exact_predicates_inexact_constructions_kernel.h>
#include <CGAL/Polygon_mesh_processing/corefinement.h>
#include <CGAL/Polygon_mesh_processing/measure.h>
#include <CGAL/Polygon_mesh_processing/orientation.h>
#include <CGAL/Side_of_triangle_mesh.h>
#include <CGAL/Surface_mesh.h>

#include <algorithm>
#include <array>
#include <csignal>
#include <map>
#include <optional>
#include <unordered_map>

namespace Slic3r { namespace MeshBoolean { namespace mcut {

// As in MeshBoolean.cpp.
struct McutMesh
{
    std::vector<uint32_t> faceSizesArray;
    std::vector<uint32_t> faceIndicesArray;
    std::vector<double>   vertexCoordsArray;
};

namespace {

namespace PMP = CGAL::Polygon_mesh_processing;
using K  = CGAL::Exact_predicates_inexact_constructions_kernel;
using SM = CGAL::Surface_mesh<K::Point_3>;

struct Solid
{
    SM     mesh;
    double volume = 0.;
    int    shells = 1;
    std::array<double, 3> lo { 1e300, 1e300, 1e300 }, hi { -1e300, -1e300, -1e300 };

    explicit Solid(SM &&m, int n) : mesh(std::move(m)), shells(n)
    {
        volume = CGAL::to_double(PMP::volume(mesh));
        for (auto v : mesh.vertices())
            for (int c = 0; c < 3; ++c) { const double x = mesh.point(v)[c]; lo[c] = std::min(lo[c], x); hi[c] = std::max(hi[c], x); }
    }
    bool may_touch(const Solid &o) const
    {
        for (int c = 0; c < 3; ++c) if (hi[c] < o.lo[c] || o.hi[c] < lo[c]) return false;
        return true;
    }
    double size() const { return std::sqrt((hi[0] - lo[0]) * (hi[0] - lo[0]) + (hi[1] - lo[1]) * (hi[1] - lo[1]) + (hi[2] - lo[2]) * (hi[2] - lo[2])); }
};

struct Faces { std::vector<std::array<double, 3>> v; std::vector<std::array<uint32_t, 3>> f; };

// Corners at the very same place made one, faces without area by number dropped.
std::optional<Faces> welded(const McutMesh &m)
{
    struct H { size_t operator()(const std::array<double, 3> &p) const { size_t h = 0; for (double x : p) h = h * 1099511628211ull ^ std::hash<double>()(x); return h; } };
    Faces out;
    std::unordered_map<std::array<double, 3>, uint32_t, H> id;
    std::vector<uint32_t> to(m.vertexCoordsArray.size() / 3);
    id.reserve(to.size());
    for (size_t i = 0; i < to.size(); ++i) {
        std::array<double, 3> p { m.vertexCoordsArray[3 * i] + 0., m.vertexCoordsArray[3 * i + 1] + 0., m.vertexCoordsArray[3 * i + 2] + 0. };
        for (double &x : p) { if (! std::isfinite(x)) return std::nullopt; if (x == 0.) x = 0.; }   // -0 is 0
        const auto r = id.emplace(p, uint32_t(out.v.size()));
        if (r.second) out.v.push_back(p);
        to[i] = r.first->second;
    }
    size_t k = 0;
    for (uint32_t n : m.faceSizesArray) {
        if (n != 3 || k + 3 > m.faceIndicesArray.size()) return std::nullopt;
        std::array<uint32_t, 3> t;
        for (int j = 0; j < 3; ++j) { const uint32_t i = m.faceIndicesArray[k + j]; if (i >= to.size()) return std::nullopt; t[j] = to[i]; }
        k += 3;
        if (t[0] != t[1] && t[1] != t[2] && t[2] != t[0]) out.f.push_back(t);
    }
    return out;
}

// The closed shells of a mesh. Two that only share an edge or a corner are two.
std::optional<std::vector<SM>> shells(const Faces &m)
{
    auto key = [](uint32_t a, uint32_t b) { return a < b ? (uint64_t(a) << 32) | b : (uint64_t(b) << 32) | a; };
    std::vector<std::pair<uint64_t, uint32_t>> e;
    e.reserve(m.f.size() * 3);
    for (uint32_t f = 0; f < m.f.size(); ++f) for (int i = 0; i < 3; ++i) e.emplace_back(key(m.f[f][i], m.f[f][(i + 1) % 3]), f);
    std::sort(e.begin(), e.end());
    std::vector<uint32_t> up(m.f.size());
    for (uint32_t i = 0; i < up.size(); ++i) up[i] = i;
    auto root = [&](uint32_t x) { while (up[x] != x) { up[x] = up[up[x]]; x = up[x]; } return x; };
    for (size_t i = 0; i < e.size();) {
        size_t j = i;
        while (j < e.size() && e[j].first == e[i].first) ++j;
        if (j - i == 1) return std::nullopt;   // open
        if (j - i == 2) up[root(e[i].second)] = root(e[i + 1].second);
        i = j;
    }
    std::vector<SM> out;
    std::unordered_map<uint32_t, size_t> which;
    std::vector<std::unordered_map<uint32_t, SM::Vertex_index>> vi;
    for (uint32_t f = 0; f < m.f.size(); ++f) {
        const auto r = which.emplace(root(f), out.size());
        if (r.second) { out.emplace_back(); vi.emplace_back(); }
        SM &s = out[r.first->second];
        std::array<SM::Vertex_index, 3> t;
        for (int i = 0; i < 3; ++i) {
            const auto q = vi[r.first->second].emplace(m.f[f][i], SM::Vertex_index());
            if (q.second) { const auto &p = m.v[m.f[f][i]]; q.first->second = s.add_vertex(K::Point_3(p[0], p[1], p[2])); }
            t[i] = q.first->second;
        }
        if (s.add_face(t[0], t[1], t[2]) == SM::null_face()) return std::nullopt;   // not manifold
    }
    for (const SM &s : out) if (! CGAL::is_closed(s)) return std::nullopt;
    return out;
}

enum class Op { Union, Minus, Intersect };

// A boolean can only give so much: outside this it is wrong for sure.
bool possible(Op op, double a, double b, double r)
{
    const double t = 1e-4 * std::max(a, b);
    switch (op) {
    case Op::Union:     return r >= std::max(a, b) - t && r <= a + b + t;
    case Op::Minus:     return r >= a - b - t && r <= a + t && r >= -t;
    default:            return r >= -t && r <= std::min(a, b) + t;
    }
}

McutMesh to_mcut(const SM &m)
{
    McutMesh r;
    std::vector<uint32_t> id(m.num_vertices() + m.number_of_removed_vertices(), 0);
    uint32_t n = 0;
    for (auto v : m.vertices()) { const auto &p = m.point(v); r.vertexCoordsArray.insert(r.vertexCoordsArray.end(), { p[0], p[1], p[2] }); id[size_t(v)] = n++; }
    for (auto f : m.faces()) { for (auto v : CGAL::vertices_around_face(m.halfedge(f), m)) r.faceIndicesArray.push_back(id[size_t(v)]); r.faceSizesArray.push_back(3); }
    return r;
}

// `out` empty and true = nothing is left.
bool by_cgal(const Solid &a, const Solid &b, Op op, std::optional<Solid> &out)
{
    SM   x = a.mesh, y = b.mesh, r;
    bool ok = false, hw = false;
    try {
        try_catch_signal({ SIGSEGV, SIGFPE }, [&] {
            const auto &p = PMP::parameters::throw_on_self_intersection(true);
            ok = op == Op::Union ? PMP::corefine_and_compute_union(x, y, r, p, p) :
                 op == Op::Minus ? PMP::corefine_and_compute_difference(x, y, r, p, p) : PMP::corefine_and_compute_intersection(x, y, r, p, p);
        }, [&] { hw = true; });
    } catch (...) { ok = false; }
    if (! ok || hw) return false;
    out.reset();
    if (r.number_of_faces() == 0) return op != Op::Union;
    r.collect_garbage();
    if (! CGAL::is_closed(r)) return false;
    Solid s(std::move(r), 2);   // it may have several shells: never for mcut again without counting them
    if (! possible(op, a.volume, b.volume, s.volume)) return false;
    out = std::move(s);
    return true;
}

bool by_mcut(const Solid &a, const Solid &b, Op op, std::optional<Solid> &out)
{
    McutMesh x = to_mcut(a.mesh);
    const McutMesh y = to_mcut(b.mesh);
    // the merge of both meshes a failed UNION falls back to must not pass for a union
    const size_t sum = x.faceSizesArray.size() + y.faceSizesArray.size();
    if (! do_boolean_single(x, y, op == Op::Union ? "UNION" : op == Op::Minus ? "A_NOT_B" : "INTERSECTION") || x.faceSizesArray.empty()) return false;
    if (op == Op::Union && x.faceSizesArray.size() == sum) return false;
    const auto w = welded(x);
    if (! w) return false;
    auto s = shells(*w);
    if (! s || s->empty()) return false;
    const int n = int(s->size());
    SM all = std::move((*s)[0]);
    for (int i = 1; i < n; ++i) all.join((*s)[size_t(i)]);
    Solid r(std::move(all), n);
    // mcut nudges the tool by 1e-4 of its size when something coincides, and calls inside and outside by the pieces it finds: a
    // result right at the limit (nothing cut, nothing shared) is a call it is known to get wrong
    if (! possible(op, a.volume, b.volume, r.volume)) return false;
    const double t = 1e-3 * std::max(a.volume, b.volume);
    if (op == Op::Union ? r.volume > a.volume + b.volume - t || r.volume < std::max(a.volume, b.volume) + t :
        op == Op::Minus ? r.volume > a.volume - t || r.volume < a.volume - b.volume + t || r.volume < t :
                          r.volume < t || r.volume > std::min(a.volume, b.volume) - t) return false;
    out = std::move(r);
    return true;
}

bool pair_op(const Solid &a, const Solid &b, Op op, std::optional<Solid> &out)
{
    if (by_cgal(a, b, op, out)) return true;
    // CGAL refuses a mesh that crosses itself where the other one cuts it; mcut may still do it, and is checked
    return a.shells == 1 && b.shells == 1 && by_mcut(a, b, op, out);
}

// Outer shells with their cavities.
std::optional<std::vector<Solid>> solids(const McutMesh &m)
{
    const auto w = welded(m);
    if (! w) return std::nullopt;
    auto s = shells(*w);
    if (! s) return std::nullopt;
    std::vector<Solid> out, holes;
    for (SM &q : *s) { Solid x(std::move(q), 1); if (x.volume == 0.) continue; (x.volume > 0. ? out : holes).push_back(std::move(x)); }
    std::sort(out.begin(), out.end(), [](const Solid &a, const Solid &b) { return a.volume < b.volume; });
    std::vector<std::vector<size_t>> mine(out.size());
    for (size_t h = 0; h < holes.size(); ++h) {
        const auto p = holes[h].mesh.point(*holes[h].mesh.vertices().begin());
        bool found = false;
        for (size_t i = 0; i < out.size() && ! found; ++i)   // the smallest that holds it
            if (out[i].volume > -holes[h].volume && holes[h].may_touch(out[i]) &&
                CGAL::Side_of_triangle_mesh<SM, K>(out[i].mesh)(p) != CGAL::ON_UNBOUNDED_SIDE) { mine[i].push_back(h); found = true; }
        if (! found) { PMP::reverse_face_orientations(holes[h].mesh); out.emplace_back(std::move(holes[h].mesh), 1); mine.emplace_back(); }   // just inside out
    }
    for (size_t i = 0; i < out.size(); ++i)
        if (! mine[i].empty()) {
            SM all = std::move(out[i].mesh);
            for (size_t h : mine[i]) all.join(holes[h].mesh);
            out[i] = Solid(std::move(all), 1 + int(mine[i].size()));
        }
    return out;
}

// Joins the ones that overlap: afterwards none touches another.
bool join(std::vector<Solid> &s)
{
    std::vector<Solid> done;
    for (Solid &x : s) {
        std::optional<Solid> cur = std::move(x);
        for (size_t i = 0; i < done.size();) {
            if (! cur->may_touch(done[i])) { ++i; continue; }
            std::optional<Solid> r;
            if (! pair_op(*cur, done[i], Op::Union, r) || ! r) return false;
            // apart after all: as they were, so that each stays a small one
            if (std::abs(r->volume - cur->volume - done[i].volume) < 1e-9 * (cur->volume + done[i].volume) &&
                r->mesh.number_of_faces() == cur->mesh.number_of_faces() + done[i].mesh.number_of_faces()) { ++i; continue; }
            cur = std::move(r);
            done.erase(done.begin() + long(i));
            i = 0;
        }
        done.push_back(std::move(*cur));
    }
    s = std::move(done);
    return true;
}

} // namespace

bool do_boolean_solids(McutMesh &src, const McutMesh &cut, const std::string &opts)
{
    const Op op = opts == "UNION" ? Op::Union : opts == "A_NOT_B" ? Op::Minus : Op::Intersect;
    if (opts != "UNION" && opts != "A_NOT_B" && opts != "INTERSECTION") return false;
    auto a = solids(src), b = solids(cut);
    if (! a || ! b) { NeoDebug::write(NeoDebug::COLORSTITCH, "[BOOLEAN] solids: an input is open or not manifold, op " + opts); return false; }
    std::vector<Solid> out;
    bool ok = true;
    if (op == Op::Union) {
        out = std::move(*a);
        for (Solid &x : *b) out.push_back(std::move(x));
        ok = join(out);
    } else {
        ok = join(*a) && join(*b);
        for (Solid &x : *a) {
            if (! ok) break;
            if (op == Op::Minus) {
                std::optional<Solid> cur = std::move(x);
                for (const Solid &y : *b) {
                    if (! cur || ! ok) break;
                    if (! cur->may_touch(y)) continue;
                    std::optional<Solid> r;
                    ok  = pair_op(*cur, y, op, r);
                    cur = std::move(r);
                }
                if (ok && cur) out.push_back(std::move(*cur));
            } else
                for (const Solid &y : *b) {
                    if (! ok) break;
                    if (! x.may_touch(y)) continue;
                    std::optional<Solid> r;
                    ok = pair_op(x, y, op, r);
                    if (ok && r) out.push_back(std::move(*r));
                }
        }
    }
    if (! ok) { NeoDebug::write(NeoDebug::COLORSTITCH, "[BOOLEAN] solids: a pair could not be worked out, op " + opts); return false; }
    McutMesh all;
    for (const Solid &s : out) {
        const McutMesh   q    = to_mcut(s.mesh);
        const uint32_t   base = uint32_t(all.vertexCoordsArray.size() / 3);
        all.vertexCoordsArray.insert(all.vertexCoordsArray.end(), q.vertexCoordsArray.begin(), q.vertexCoordsArray.end());
        for (uint32_t i : q.faceIndicesArray) all.faceIndicesArray.push_back(i + base);
        all.faceSizesArray.insert(all.faceSizesArray.end(), q.faceSizesArray.begin(), q.faceSizesArray.end());
    }
    src = std::move(all);
    return true;
}

}}} // namespace Slic3r::MeshBoolean::mcut
