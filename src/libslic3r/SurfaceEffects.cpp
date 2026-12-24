// NEOTKO_SURFACE_TAG — Surface Effects (2_51). See SurfaceEffects.hpp.
// Smooth = the "v5" pass of the wrap prototypes (reports/envoltura_mimic, 19-nov-2026), on a zone picked by hand.
#include "SurfaceEffects.hpp"
#include "AABBMesh.hpp"
#include "TriangleMesh.hpp"
#include "SurfacePatterns.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <queue>
#include <unordered_map>

#include <tbb/blocked_range.h>
#include <tbb/parallel_for.h>
#include <tbb/parallel_sort.h>

namespace Slic3r {
namespace SurfaceEffects {

namespace {

inline uint64_t ekey(int a, int b)
{
    if (a > b) std::swap(a, b);
    return (uint64_t(uint32_t(a)) << 32) | uint64_t(uint32_t(b));
}

// Neighbour across edge i (v[i] -> v[i+1]); -1 = open edge.
std::vector<std::array<int, 3>> face_neighbours(const indexed_triangle_set &its)
{
    std::unordered_map<uint64_t, std::array<int, 2>> em;
    em.reserve(its.indices.size() * 2);
    for (int f = 0; f < int(its.indices.size()); ++f)
        for (int i = 0; i < 3; ++i) {
            auto it = em.try_emplace(ekey(its.indices[f][i], its.indices[f][(i + 1) % 3]), std::array<int, 2>{ -1, -1 }).first;
            if (it->second[0] < 0) it->second[0] = f; else if (it->second[1] < 0) it->second[1] = f;
        }
    std::vector<std::array<int, 3>> nb(its.indices.size(), { -1, -1, -1 });
    for (int f = 0; f < int(its.indices.size()); ++f)
        for (int i = 0; i < 3; ++i) {
            const auto &e = em[ekey(its.indices[f][i], its.indices[f][(i + 1) % 3])];
            nb[f][i] = e[0] == f ? e[1] : e[0];
        }
    return nb;
}

double face_area(const indexed_triangle_set &its, int f)
{
    const Vec3d a = its.vertices[its.indices[f][0]].cast<double>(), b = its.vertices[its.indices[f][1]].cast<double>(),
                c = its.vertices[its.indices[f][2]].cast<double>();
    return 0.5 * (b - a).cross(c - a).norm();
}

// Faces inside the closed curve: the faces the curve crosses (walked edge to edge, so the outline has no
// hole to leak through) + every piece of the rest except the biggest (the outside). `border` = crossed.
bool zone_faces(const indexed_triangle_set &its, const std::vector<Vec3d> &curve, std::vector<char> &zone,
                std::vector<char> &border, std::string &err, std::string *dbg = nullptr)
{
    const size_t nf = its.indices.size();
    zone.assign(nf, 0);
    border.assign(nf, 0);
    if (curve.size() < 3) { err = "the shape has too few points"; return false; }
    const AABBMesh aabb(its);
    const auto     nb = face_neighbours(its);
    auto face_of = [&](const Vec3d &p) { int i = -1; Vec3d c; aabb.squared_distance(p, i, c); return i; };
    auto adjacent = [&](int a, int b) { return a == b || nb[a][0] == b || nb[a][1] == b || nb[a][2] == b; };
    std::function<void(const Vec3d &, int, const Vec3d &, int, int)> walk = [&](const Vec3d &a, int fa, const Vec3d &b, int fb, int depth) {
        if (fa < 0 || fb < 0 || adjacent(fa, fb) || depth > 20)
            return;
        const Vec3d m  = 0.5 * (a + b);
        const int   fm = face_of(m);
        if (fm < 0) return;
        border[fm] = 1;
        walk(a, fa, m, fm, depth + 1);
        walk(m, fm, b, fb, depth + 1);
    };
    std::vector<int> cf(curve.size());
    for (size_t i = 0; i < curve.size(); ++i) {
        cf[i] = face_of(curve[i]);
        if (cf[i] >= 0) border[cf[i]] = 1;
    }
    for (size_t i = 0; i < curve.size(); ++i) {
        const size_t j = (i + 1) % curve.size();
        walk(curve[i], cf[i], curve[j], cf[j], 0);
    }
    // pieces of what is left, through edges only
    std::vector<int>    comp(nf, -1);
    std::vector<double> area;
    for (size_t s = 0; s < nf; ++s) {
        if (border[s] || comp[s] >= 0) continue;
        const int id = int(area.size());
        area.push_back(0.);
        std::vector<int> st{ int(s) };
        comp[s] = id;
        while (!st.empty()) {
            const int f = st.back(); st.pop_back();
            area[id] += face_area(its, f);
            for (int k = 0; k < 3; ++k) {
                const int g = nb[f][k];
                if (g >= 0 && !border[g] && comp[g] < 0) { comp[g] = id; st.push_back(g); }
            }
        }
    }
    if (dbg) {
        size_t nb_ = 0; for (char b : border) nb_ += b;
        char buf[160];
        std::snprintf(buf, sizeof(buf), " zone: faces %zu, crossed %zu, pieces %zu", nf, nb_, area.size());
        *dbg += buf;
        std::vector<double> a = area; std::sort(a.rbegin(), a.rend());
        for (size_t i = 0; i < std::min<size_t>(a.size(), 4); ++i) { std::snprintf(buf, sizeof(buf), " [%.1f mm2]", a[i]); *dbg += buf; }
    }
    if (area.size() < 2) { err = "the shape does not close a zone on this part"; return false; }
    const int outside = int(std::max_element(area.begin(), area.end()) - area.begin());
    // 19-nov (Pikachu): a part made of several loose shells (eyes, highlights) - a shell the line never touches
    // is not inside. Only pieces next to a crossed face count.
    std::vector<char> touches(area.size(), 0);
    for (size_t f = 0; f < nf; ++f)
        if (border[f])
            for (int k = 0; k < 3; ++k) { const int g = nb[f][k]; if (g >= 0 && comp[g] >= 0) touches[comp[g]] = 1; }
    for (size_t f = 0; f < nf; ++f)
        zone[f] = border[f] || (comp[f] >= 0 && comp[f] != outside && touches[comp[f]]);
    return true;
}

// The zone as a decal sees it: faces whose centre falls inside the outline seen along `dir` and that nothing of
// the part hides from that side. For when the flood leaks: the line ran over another shell (an eye) and left the
// surface under it open (19-nov, Pikachu). `border` = zone faces with a corner outside the outline.
bool zone_by_view(const indexed_triangle_set &its, const std::vector<Vec3d> &curve, const Vec3d &centre, const Vec3d &dir0,
                  const Vec3d &up0, std::vector<char> &zone, std::vector<char> &border, std::string &err)
{
    const size_t nf = its.indices.size();
    zone.assign(nf, 0);
    border.assign(nf, 0);
    const Vec3d n  = dir0.squaredNorm() > 1e-20 ? Vec3d(dir0.normalized()) : Vec3d::UnitZ();
    Vec3d       up = up0 - n * up0.dot(n);
    up             = up.squaredNorm() > 1e-20 ? Vec3d(up.normalized()) : Vec3d(n.cross(Vec3d::UnitX()).normalized());
    const Vec3d rt = up.cross(n).normalized();
    std::vector<Vec2d> poly;
    Vec2d lo = Vec2d::Constant(1e30), hi = Vec2d::Constant(-1e30);
    for (const Vec3d &q : curve) { poly.emplace_back(rt.dot(q - centre), up.dot(q - centre)); lo = lo.cwiseMin(poly.back()); hi = hi.cwiseMax(poly.back()); }
    auto inside = [&](const Vec2d &q) {
        if (q.x() < lo.x() || q.y() < lo.y() || q.x() > hi.x() || q.y() > hi.y()) return false;
        bool in = false;
        for (size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++)
            if ((poly[i].y() > q.y()) != (poly[j].y() > q.y()) &&
                q.x() < (poly[j].x() - poly[i].x()) * (q.y() - poly[i].y()) / (poly[j].y() - poly[i].y()) + poly[i].x())
                in = !in;
        return in;
    };
    const AABBMesh aabb(its);
    size_t n_in = 0;
    for (size_t f = 0; f < nf; ++f) {
        const auto &t = its.indices[f];
        Vec3d c = Vec3d::Zero();
        int   corners_in = 0;
        for (int i = 0; i < 3; ++i) {
            const Vec3d v = its.vertices[t[i]].cast<double>();
            c += v;
            corners_in += inside(Vec2d(rt.dot(v - centre), up.dot(v - centre)));
        }
        c /= 3.;
        if (!inside(Vec2d(rt.dot(c - centre), up.dot(c - centre))))
            continue;
        const Vec3d a = its.vertices[t[0]].cast<double>(), b = its.vertices[t[1]].cast<double>(), d = its.vertices[t[2]].cast<double>();
        if ((b - a).cross(d - a).dot(n) <= 0.)   // facing away from the shape's side
            continue;
        const AABBMesh::hit_result h = aabb.query_ray_hit(c + n * 0.01, n);
        if (h.is_hit() && h.distance() < 1e6)   // something of the part in front of it
            continue;
        zone[f] = 1;
        border[f] = corners_in < 3;
        ++n_in;
    }
    if (n_in == 0) { err = "nothing of this part is visible inside the shape"; return false; }
    return true;
}

double polygon_area_seen(const std::vector<Vec3d> &curve, const Vec3d &centre, const Vec3d &dir0, const Vec3d &up0)
{
    const Vec3d n  = dir0.squaredNorm() > 1e-20 ? Vec3d(dir0.normalized()) : Vec3d::UnitZ();
    Vec3d       up = up0 - n * up0.dot(n);
    up             = up.squaredNorm() > 1e-20 ? Vec3d(up.normalized()) : Vec3d(n.cross(Vec3d::UnitX()).normalized());
    const Vec3d rt = up.cross(n).normalized();
    double a = 0.;
    for (size_t i = 0, j = curve.size() - 1; i < curve.size(); j = i++) {
        const double xi = rt.dot(curve[i] - centre), yi = up.dot(curve[i] - centre), xj = rt.dot(curve[j] - centre), yj = up.dot(curve[j] - centre);
        a += xj * yi - xi * yj;
    }
    return std::abs(a) * 0.5;
}

// Splits the faces that have marked edges (`mid`: edge -> its new vertex), 1 -> 2, 3 or 4 so no T joint is left.
// Zone flags follow their face.
void split_faces(indexed_triangle_set &its, std::vector<char> &zone, const std::unordered_map<uint64_t, int> &mid)
{
    const size_t nf = its.indices.size();
    std::vector<char> end(its.vertices.size(), 0);   // corners of a marked edge: most faces have none and skip the look-up
    for (const auto &kv : mid) { end[size_t(kv.first >> 32)] = 1; end[size_t(kv.first & 0xffffffffu)] = 1; }
    for (size_t f = 0; f < nf; ++f) {
        const stl_triangle_vertex_indices t = its.indices[f];
        if (int(end[t[0]]) + int(end[t[1]]) + int(end[t[2]]) < 2) continue;
        int m[3], cnt = 0;
        for (int i = 0; i < 3; ++i) {
            auto it = mid.find(ekey(t[i], t[(i + 1) % 3]));
            m[i] = it == mid.end() ? -1 : it->second;
            cnt += m[i] >= 0;
        }
        if (cnt == 0) continue;
        const char z = zone[f];
        auto add = [&](int a, int b, int c) { its.indices.emplace_back(a, b, c); zone.push_back(z); };
        if (cnt == 3) {
            its.indices[f] = { t[0], m[0], m[2] };
            add(m[0], t[1], m[1]); add(m[2], m[1], t[2]); add(m[0], m[1], m[2]);
            continue;
        }
        int r = 0;   // rotate so the split edges come first: edge 0 = (v0, v1)
        if (cnt == 1) { while (m[r] < 0) ++r; }
        else          { while (!(m[r] >= 0 && m[(r + 1) % 3] >= 0)) ++r; }
        const int v0 = t[r], v1 = t[(r + 1) % 3], v2 = t[(r + 2) % 3];
        const int m01 = m[r], m12 = m[(r + 1) % 3];
        if (cnt == 1) {
            its.indices[f] = { v0, m01, v2 };
            add(m01, v1, v2);
        } else {
            its.indices[f] = { m01, v1, m12 };
            add(v0, m01, m12); add(v0, m12, v2);
        }
    }
}

// Split every zone edge longer than `len`, in a straight line (the faces stay flat).
// 1 = something was split, 0 = nothing left to split, -1 = stopped at max_tris
int subdivide(indexed_triangle_set &its, std::vector<char> &zone, double len, size_t max_tris, int passes = 40)
{
    const float l2 = float(len * len);
    for (int pass = 0; pass < passes; ++pass) {
        std::unordered_map<uint64_t, int> mid;
        for (size_t f = 0; f < its.indices.size(); ++f) {
            if (!zone[f]) continue;
            const auto &t = its.indices[f];
            for (int i = 0; i < 3; ++i)
                if ((its.vertices[t[i]] - its.vertices[t[(i + 1) % 3]]).squaredNorm() > l2)
                    mid.emplace(ekey(t[i], t[(i + 1) % 3]), -1);
        }
        if (mid.empty())
            return pass > 0 ? 1 : 0;
        if (its.indices.size() + 3 * mid.size() > max_tris)
            return -1;
        for (auto &kv : mid) {
            const int a = int(kv.first >> 32), b = int(kv.first & 0xffffffffu);
            kv.second = int(its.vertices.size());
            its.vertices.emplace_back(0.5f * (its.vertices[a] + its.vertices[b]));
        }
        split_faces(its, zone, mid);
    }
    return 1;
}

// Round (2_51, 20-nov): one pass of Butterfly subdivision (Dyn, Levin, Gregory 1990) on the zone. Every zone face
// becomes 4, the faces outside that share an edge are split straight. Butterfly keeps every old point where it was
// (Loop, tried first, rounded the facets but shrank the zone 0.2 mm into the ball and left a step at the outline);
// a new point on an edge a-b with both faces inside: 1/2 (a + b) + 1/8 (c + d) - 1/16 (the four wing points),
// else the midpoint. Returns -1 at max_tris, else 1.
int loop_pass(indexed_triangle_set &its, std::vector<char> &zone, size_t max_tris)
{
    const size_t nv = its.vertices.size(), nf = its.indices.size();
    struct E { int f[2] = { -1, -1 }; int opp[2] = { -1, -1 }; int n = 0; };
    std::unordered_map<uint64_t, E> em;
    em.reserve(nf * 2);
    for (size_t f = 0; f < nf; ++f)
        for (int i = 0; i < 3; ++i) {
            E &e = em[ekey(its.indices[f][i], its.indices[f][(i + 1) % 3])];
            if (e.n < 2) { e.f[e.n] = int(f); e.opp[e.n] = its.indices[f][(i + 2) % 3]; }
            ++e.n;
        }
    std::unordered_map<uint64_t, int> mid;
    for (size_t f = 0; f < nf; ++f)
        if (zone[f])
            for (int i = 0; i < 3; ++i)
                mid.emplace(ekey(its.indices[f][i], its.indices[f][(i + 1) % 3]), -1);
    if (mid.empty()) return 1;
    if (nf + 3 * mid.size() > max_tris) return -1;
    // the point across edge (x, y) from vertex `not_v` (-1 = none, or that face is not in the zone: 20-nov, a
    // painted top of a 12-triangle cube took its wings from the side walls and rose 1.25x the cube's height)
    auto across = [&](int x, int y, int not_v) {
        auto it = em.find(ekey(x, y));
        if (it == em.end() || it->second.n != 2) return -1;
        const int k = it->second.opp[0] == not_v ? 1 : 0;
        return zone[it->second.f[k]] ? it->second.opp[k] : -1;
    };
    for (auto &kv : mid) {
        const int a = int(kv.first >> 32), b = int(kv.first & 0xffffffffu);
        const E  &e = em[kv.first];
        Vec3d q = 0.5 * (its.vertices[a].cast<double>() + its.vertices[b].cast<double>());
        if (e.n == 2 && zone[e.f[0]] && zone[e.f[1]]) {
            const int c = e.opp[0], d = e.opp[1];
            const int w1 = across(a, c, b), w2 = across(b, c, a), w3 = across(a, d, b), w4 = across(b, d, a);
            if (w1 >= 0 && w2 >= 0 && w3 >= 0 && w4 >= 0)
                q += 0.125 * (its.vertices[c].cast<double>() + its.vertices[d].cast<double>()) -
                     0.0625 * (its.vertices[w1].cast<double>() + its.vertices[w2].cast<double>() +
                               its.vertices[w3].cast<double>() + its.vertices[w4].cast<double>());
        }
        kv.second = int(its.vertices.size());
        its.vertices.emplace_back(q.cast<float>());
    }
    split_faces(its, zone, mid);
    return 1;
}

// 3D value noise (hash on the lattice, smooth trilinear), 0..1
inline double hash3(int x, int y, int z, int s)
{
    uint32_t h = uint32_t(x) * 374761393u + uint32_t(y) * 668265263u + uint32_t(z) * 2147483647u + uint32_t(s) * 144665u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    return double(h & 0xffffff) / double(0xffffff);
}
double vnoise(const Vec3d &p, int s)
{
    const int x = int(std::floor(p.x())), y = int(std::floor(p.y())), z = int(std::floor(p.z()));
    auto sm = [](double t) { return t * t * (3. - 2. * t); };
    const double fx = sm(p.x() - x), fy = sm(p.y() - y), fz = sm(p.z() - z);
    double c[2][2][2];
    for (int i = 0; i < 2; ++i) for (int j = 0; j < 2; ++j) for (int k = 0; k < 2; ++k) c[i][j][k] = hash3(x + i, y + j, z + k, s);
    auto L = [](double a, double b, double t) { return a + (b - a) * t; };
    return L(L(L(c[0][0][0], c[1][0][0], fx), L(c[0][1][0], c[1][1][0], fx), fy),
             L(L(c[0][0][1], c[1][0][1], fx), L(c[0][1][1], c[1][1][1], fx), fy), fz);
}
double fbm(const Vec3d &p, int s)
{
    double v = 0., a = 0.5, n = 0.;
    Vec3d  q = p;
    for (int o = 0; o < 4; ++o) { v += a * vnoise(q, s + o * 101); n += a; a *= 0.5; q *= 2.03; }
    return v / n;
}

// Flood first (exact on one shell); if what it calls inside is far from the outline's area as seen from the shape,
// the line left the surface open somewhere (it ran over another shell) and the zone is taken as a decal sees it.
// NEOTKO_SURFACE_TAG 2_52 (22-dic-2026) — Clean edges. An effect only moves corners, so an edge of the drawing that falls between
// corners came out as a staircase as big as Detail, and long CAD slivers made hairs of it; a finer Detail made four times the
// triangles and hardly fewer steps. Here the faces of the zone (still flat, nothing has moved yet) are made to follow the drawing:
//  1. of each two coplanar faces, the diagonal that leaves no slivers; 2. the zone cut along the shape's own line; 3. edges halved
//  only where the drawing bends between their ends; 4. faces cut where it crosses its foot, middle and top; 5. the diagonal that
//  follows it best. The surface itself does not change: every new point lies on an old face.
// Study and measures: reports/surface_effects/bordes_limpios_22dic.
struct Cleaner
{
    using Field = std::function<double(const Vec3d &, const Vec3d &)>;
    indexed_triangle_set &m;
    std::vector<char>    &zone;
    std::vector<Vec3d>    n;   // a normal per corner
    std::vector<double>   g;   // the drawing at each corner, 0..1

    Cleaner(indexed_triangle_set &mesh, std::vector<char> &z) : m(mesh), zone(z)
    {
        // a corner of the zone leans as the zone does: with the faces outside too, the rim of a cube's side leaned 45 degrees and
        // passed it on to the points cut next to it
        n.assign(m.vertices.size(), Vec3d::Zero());
        std::vector<char> in(m.vertices.size(), 0);
        for (size_t f = 0; f < zone.size(); ++f) if (zone[f]) for (int i = 0; i < 3; ++i) in[m.indices[f][i]] = 1;
        for (size_t f = 0; f < zone.size(); ++f) {
            const auto &t = m.indices[f];
            const Vec3d a = at(t[0]), fn = (at(t[1]) - a).cross(at(t[2]) - a);
            for (int i = 0; i < 3; ++i) if (zone[f] || !in[t[i]]) n[t[i]] += fn;
        }
        for (Vec3d &v : n) if (v.squaredNorm() > 1e-30) v.normalize();
    }
    Vec3d at(int v) const { return m.vertices[size_t(v)].cast<double>(); }
    Vec3d normal(int a, int b, double x) const { const Vec3d q = n[a] * (1. - x) + n[b] * x; return q.squaredNorm() > 1e-20 ? Vec3d(q.normalized()) : n[a]; }
    double value(const Field &f, int a, int b, double x) const { return f(at(a) + (at(b) - at(a)) * x, normal(a, b, x)); }

    // every edge of the zone once
    std::vector<uint64_t> edges() const
    {
        std::vector<uint64_t> e;
        for (size_t f = 0; f < zone.size(); ++f)
            if (zone[f])
                for (int i = 0; i < 3; ++i) e.push_back(ekey(m.indices[f][i], m.indices[f][(i + 1) % 3]));
        tbb::parallel_sort(e.begin(), e.end());
        e.erase(std::unique(e.begin(), e.end()), e.end());
        return e;
    }
    // a new corner at `x` of each edge that has one (x < 0 = none), worth `gv`
    size_t split(const std::vector<uint64_t> &e, const std::vector<float> &x, const std::vector<float> &gv)
    {
        std::unordered_map<uint64_t, int> mid;
        for (size_t i = 0; i < e.size(); ++i) {
            if (x[i] < 0.f) continue;
            const int   a = int(e[i] >> 32), b = int(e[i] & 0xffffffffu);
            const Vec3d q = at(a) + (at(b) - at(a)) * double(x[i]), nn = normal(a, b, x[i]);
            mid[e[i]] = int(m.vertices.size());
            m.vertices.emplace_back(q.cast<float>());
            n.push_back(nn);
            g.push_back(gv[i]);
        }
        if (!mid.empty()) split_faces(m, zone, mid);
        return mid.size();
    }
    // Cuts the faces along field = level. `val` = the field at each corner. A corner on the line (within `eps`) stays as it is.
    size_t cut(const Field &f, double level, const std::vector<double> &val, double eps, bool level_is_value)
    {
        const std::vector<uint64_t> e = edges();
        std::vector<float> x(e.size(), -1.f), gv(e.size(), 0.f);
        tbb::parallel_for(tbb::blocked_range<size_t>(0, e.size()), [&](const tbb::blocked_range<size_t> &r) {
            for (size_t i = r.begin(); i != r.end(); ++i) {
                const int    a = int(e[i] >> 32), b = int(e[i] & 0xffffffffu);
                const double va = val[a] - level, vb = val[b] - level;
                if (std::abs(va) < eps || std::abs(vb) < eps || (va > 0.) == (vb > 0.)) continue;
                // never nearer than this to a corner: closer, rounding turns the sliver over
                const double gap = 0.004 / std::max((at(a) - at(b)).norm(), 1e-9);
                if (gap > 0.34) continue;
                double lo = 0., hi = 1.;
                for (int k = 0; k < 14; ++k) { const double c = 0.5 * (lo + hi); ((value(f, a, b, c) - level > 0.) == (va > 0.) ? lo : hi) = c; }
                x[i]  = float(std::clamp(0.5 * (lo + hi), std::max(gap, 0.02), 1. - std::max(gap, 0.02)));
                gv[i] = float(level_is_value ? level : 0.);
            }
        });
        return split(e, x, gv);
    }
    // Halves the edges longer than `fine` whose inside is not the straight line between their ends (by more than `tol`).
    size_t refine(const Field &f, double fine, double tol, size_t max_tris)
    {
        const std::vector<uint64_t> e = edges();
        std::vector<float> x(e.size(), -1.f), gv(e.size(), 0.f);
        tbb::parallel_for(tbb::blocked_range<size_t>(0, e.size()), [&](const tbb::blocked_range<size_t> &r) {
            for (size_t i = r.begin(); i != r.end(); ++i) {
                const int a = int(e[i] >> 32), b = int(e[i] & 0xffffffffu);
                if ((at(a) - at(b)).norm() < 1.5 * fine) continue;
                const double c = value(f, a, b, 0.5);
                bool bad = std::abs(c - 0.5 * (g[a] + g[b])) > tol;
                for (double k : { 0.25, 0.75 }) if (!bad) bad = std::abs(value(f, a, b, k) - (g[a] * (1. - k) + g[b] * k)) > tol;
                if (bad) { x[i] = 0.5f; gv[i] = float(c); }
            }
        });
        const size_t cnt = size_t(std::count_if(x.begin(), x.end(), [](float v) { return v >= 0.f; }));
        if (cnt == 0 || m.indices.size() + 3 * cnt > max_tris) return 0;
        return split(e, x, gv);
    }
    // Of each two nearly coplanar faces of the zone, the better diagonal: with `f`, the one the drawing runs straighter along;
    // else (or a draw) the Delaunay one. Works from a queue, so it costs what it changes.
    size_t flip(const Field *f)
    {
        std::vector<std::pair<uint64_t, uint32_t>> e;
        for (size_t q = 0; q < zone.size(); ++q)
            if (zone[q])
                for (int i = 0; i < 3; ++i) e.emplace_back(ekey(m.indices[q][i], m.indices[q][(i + 1) % 3]), uint32_t(q * 3 + i));
        tbb::parallel_sort(e.begin(), e.end());
        std::vector<std::array<int, 3>> nb(zone.size(), { -1, -1, -1 });
        std::vector<uint32_t> todo;
        for (size_t i = 0; i < e.size();) {
            size_t j = i;
            while (j < e.size() && e[j].first == e[i].first) ++j;
            if (j - i == 2) {
                nb[e[i].second / 3][e[i].second % 3]         = int(e[i + 1].second / 3);
                nb[e[i + 1].second / 3][e[i + 1].second % 3] = int(e[i].second / 3);
                todo.push_back(e[i].second);
            }
            i = j;
        }
        auto err = [&](int a, int b) {
            double w = 0.;
            for (double k : { 0.5, 0.25, 0.75 }) w = std::max(w, std::abs(value(*f, a, b, k) - (g[a] * (1. - k) + g[b] * k)));
            return w;
        };
        auto angle = [](const Vec3d &o, const Vec3d &x, const Vec3d &y) { return std::atan2((x - o).cross(y - o).norm(), (x - o).dot(y - o)); };
        auto swap_nb = [&](int face, uint64_t key, int now) {
            if (face < 0) return;
            for (int k = 0; k < 3; ++k) if (ekey(m.indices[face][k], m.indices[face][(k + 1) % 3]) == key) nb[face][k] = now;
        };
        size_t done = 0;
        const size_t most = todo.size() * 6 + 100;
        for (size_t s = 0; s < todo.size() && s < most; ++s) {
            const int p = int(todo[s] / 3), i = int(todo[s] % 3), h = nb[p][i];
            if (h < 0) continue;
            const auto t = m.indices[p], u = m.indices[h];
            const int  a = t[i], b = t[(i + 1) % 3], c = t[(i + 2) % 3];
            int j = 0;
            while (j < 3 && !(u[j] == b && u[(j + 1) % 3] == a)) ++j;
            if (j == 3) continue;
            const int d = u[(j + 2) % 3];
            if (c == d) continue;
            const Vec3d A = at(a), B = at(b), C = at(c), D = at(d), n1 = (B - A).cross(C - A), n2 = (A - B).cross(D - B);
            const double l1 = n1.norm(), l2 = n2.norm();
            if (n1.dot(n2) < 0.9997 * l1 * l2) continue;   // 1.4 degrees: the shape of the part is not touched
            const Vec3d  nn = (n1 + n2).normalized();
            const double least = 1e-3 * (l1 + l2);
            if ((A - C).cross(D - C).dot(nn) < least || (D - C).cross(B - C).dot(nn) < least) continue;
            bool better = angle(C, A, B) + angle(D, A, B) > M_PI + 1e-6;
            if (f != nullptr && std::max({ g[a], g[b], g[c], g[d] }) - std::min({ g[a], g[b], g[c], g[d] }) > 0.02) {
                const double e0 = err(a, b), e1 = err(c, d);
                if (std::abs(e0 - e1) > 0.02) better = e1 < e0;
            }
            if (!better) continue;
            // height of the thinnest face: a flip may not leave one thinner than 0.0005 mm (rounding would turn it over)
            auto thin = [](const Vec3d &x, const Vec3d &y, const Vec3d &z) { return (y - x).cross(z - x).norm() / std::sqrt(std::max({ (y - x).squaredNorm(), (z - y).squaredNorm(), (x - z).squaredNorm(), 1e-20 })); };
            const double now = std::min(thin(C, A, D), thin(D, B, C));
            if (now < 5e-4 && now < std::min(thin(A, B, C), thin(B, A, D))) continue;
            const int X = nb[p][(i + 1) % 3], Y = nb[p][(i + 2) % 3], Z = nb[h][(j + 1) % 3], W = nb[h][(j + 2) % 3];
            m.indices[p] = { c, a, d };
            m.indices[h] = { d, b, c };
            nb[p] = { Y, Z, h };
            nb[h] = { W, X, p };
            swap_nb(X, ekey(b, c), h);
            swap_nb(Z, ekey(a, d), p);
            ++done;
            for (uint32_t q : { uint32_t(p * 3), uint32_t(p * 3 + 1), uint32_t(h * 3), uint32_t(h * 3 + 1) }) todo.push_back(q);
        }
        return done;
    }
};

// The side of the shape's line a point is on: + inside (once `sign` is right), and how far.
double beside(const std::vector<Vec3d> &curve, const Vec3d &q, const Vec3d &n)
{
    double best = 1e30; size_t bi = 0; double bt = 0.;
    const size_t c = curve.size();
    for (size_t i = 0; i < c; ++i) {
        const Vec3d  a = curve[i], e = curve[(i + 1) % c] - a;
        const double t = std::clamp((q - a).dot(e) / std::max(e.squaredNorm(), 1e-20), 0., 1.), d = (q - a - e * t).squaredNorm();
        if (d < best) { best = d; bi = i; bt = t; }
    }
    auto dir = [&](size_t i) { const Vec3d e = curve[(i + 1) % c] - curve[i % c]; const double l = e.norm(); return l > 1e-9 ? Vec3d(e / l) : Vec3d(Vec3d::Zero()); };
    Vec3d t = dir(bi);
    if (bt <= 1e-9) t += dir(bi + c - 1); else if (bt >= 1. - 1e-9) t += dir((bi + 1) % c);
    const Vec3d at = curve[bi] + (curve[(bi + 1) % c] - curve[bi]) * bt;
    return (n.cross(t).dot(q - at) >= 0. ? 1. : -1.) * std::sqrt(best);
}

// Runs the five steps. `values` = the drawing at every corner of the new mesh, `way` = where it moves: the normals of the mesh as it
// was, carried to the new points. (Measured again on it, two corners 0.02 mm apart could lean apart by more than that and fold.)
// False = the mesh would not stay closed (put back).
bool clean_zone(indexed_triangle_set &mesh, std::vector<char> &zone, std::vector<char> &border, const std::vector<Vec3d> *outline, const Cleaner::Field &field,
                double depth, double detail, size_t max_tris, std::vector<double> &values, std::vector<Vec3d> &way, const std::function<bool(int)> &go_on, std::string &log)
{
    const indexed_triangle_set mesh0 = mesh;
    const std::vector<char>    zone0 = zone, border0 = border;
    const size_t               open0 = its_num_open_edges(mesh);
    const double               fine  = std::max(0.05, 0.4 * detail);
    Cleaner c(mesh, zone);
    c.g.assign(mesh.vertices.size(), 0.);
    size_t flips = c.flip(nullptr), rim = 0, cuts = 0;
    if (!go_on(62)) return true;
    if (outline != nullptr && outline->size() >= 3) {
        // the faces the line crosses and two rings round them; the rest of the zone stays as found
        std::vector<char> band = border, tv(mesh.vertices.size(), 0);
        for (int k = 0; k < 2; ++k) {
            for (size_t f = 0; f < band.size(); ++f) if (band[f]) for (int i = 0; i < 3; ++i) tv[mesh.indices[f][i]] = 1;
            for (size_t f = 0; f < band.size(); ++f) for (int i = 0; i < 3; ++i) if (tv[mesh.indices[f][i]]) band[f] = 1;
        }
        double vote = 0.;
        for (size_t f = 0; f < band.size(); ++f)
            if (band[f] && !border[f]) {
                const auto &t = mesh.indices[f];
                const Vec3d q = (c.at(t[0]) + c.at(t[1]) + c.at(t[2])) / 3.;
                vote += (beside(*outline, q, c.n[t[0]]) > 0.) == (zone[f] != 0) ? 1. : -1.;
            }
        const double sign = vote >= 0. ? 1. : -1.;
        const Cleaner::Field side = [&](const Vec3d &q, const Vec3d &nn) { return sign * beside(*outline, q, nn); };
        std::vector<double> val(mesh.vertices.size(), 1.);
        std::vector<int> who;
        for (size_t v = 0; v < tv.size(); ++v) tv[v] = 0;
        for (size_t f = 0; f < band.size(); ++f) if (band[f]) for (int i = 0; i < 3; ++i) if (!tv[mesh.indices[f][i]]) { tv[mesh.indices[f][i]] = 1; who.push_back(mesh.indices[f][i]); }
        tbb::parallel_for(tbb::blocked_range<size_t>(0, who.size()), [&](const tbb::blocked_range<size_t> &r) { for (size_t i = r.begin(); i != r.end(); ++i) val[who[i]] = side(c.at(who[i]), c.n[who[i]]); });
        std::vector<char> keep = zone;
        zone = band;                      // cut only there
        const size_t nf = zone.size();
        rim = c.cut(side, 0., val, 1e-4, false);
        // split_faces left each piece where its face was or at the end, with its face's flag: ask the band's faces again
        std::vector<char> z(zone.size(), 0);
        for (size_t f = 0; f < zone.size(); ++f) {
            if (!zone[f]) { z[f] = f < nf ? keep[f] : 0; continue; }
            const auto &t = mesh.indices[f];
            z[f] = side((c.at(t[0]) + c.at(t[1]) + c.at(t[2])) / 3., (c.n[t[0]] + c.n[t[1]] + c.n[t[2]]).normalized()) > 0.;
        }
        zone.swap(z);
        border.assign(zone.size(), 0);
    }
    if (!go_on(66)) return true;
    // the drawing at each corner
    {
        std::vector<char> in(mesh.vertices.size(), 0);
        for (size_t f = 0; f < zone.size(); ++f) if (zone[f]) for (int i = 0; i < 3; ++i) in[mesh.indices[f][i]] = 1;
        c.g.assign(mesh.vertices.size(), 0.);
        tbb::parallel_for(tbb::blocked_range<size_t>(0, in.size()), [&](const tbb::blocked_range<size_t> &r) { for (size_t v = r.begin(); v != r.end(); ++v) if (in[v]) c.g[v] = field(c.at(int(v)), c.n[v]); });
    }
    const double tol = std::max(0.05, 0.025 / std::max(std::abs(depth), 1e-3));   // 0.025 mm of height, never finer than 5 % of the drawing
    size_t       halved = 0;
    if (tol < 0.5) {
        for (int k = 0; k < 6; ++k) {
            const size_t s = c.refine(field, fine, tol, max_tris);
            halved += s;
            if (s == 0) break;
            flips += c.flip(nullptr);
            if (!go_on(68 + 3 * k)) return true;
        }
        for (double level : { 0.06, 0.5, 0.94 }) {
            if (mesh.indices.size() > max_tris) break;
            cuts += c.cut(field, level, c.g, std::min(0.02, 0.4 * tol), true);
        }
        if (!go_on(88)) return true;
        flips += c.flip(&field);
    }
    const size_t open1 = its_num_open_edges(mesh);
    char buf[200];
    std::snprintf(buf, sizeof(buf), " clean edges: %zu -> %zu tris (rim %zu, halved %zu, cut %zu, turned %zu)%s", mesh0.indices.size(), mesh.indices.size(), rim, halved, cuts, flips, open1 > open0 ? " NOT CLOSED, put back" : "");
    log += buf;
    if (open1 > open0) { mesh = mesh0; zone = zone0; border = border0; return false; }
    border.resize(zone.size(), 0);
    values = c.g;
    way    = c.n;
    return true;
}

bool pick_zone(const indexed_triangle_set &its, const std::vector<Vec3d> &curve, const Params &p, std::vector<char> &zone,
               std::vector<char> &border, std::string &err, std::string *dbg)
{
    const double seen = polygon_area_seen(curve, p.centre, p.dir, p.up);
    std::string  ferr;
    bool         ok = zone_faces(its, curve, zone, border, ferr, dbg);
    double       a  = 0.;
    if (ok)
        for (size_t f = 0; f < its.indices.size(); ++f)
            if (zone[f]) a += face_area(its, f);
    char buf[160];
    std::snprintf(buf, sizeof(buf), " inside %.1f mm2 vs outline %.1f mm2", a, seen);
    if (dbg) *dbg += buf;
    if (ok && seen > 0. && a > 0.3 * seen && a < 3. * seen)
        return true;
    if (dbg) *dbg += " -> zone as seen from the shape";
    if (!zone_by_view(its, curve, p.centre, p.dir, p.up, zone, border, err))
        return false;
    if (dbg) {
        double b = 0.;
        for (size_t f = 0; f < its.indices.size(); ++f) if (zone[f]) b += face_area(its, f);
        std::snprintf(buf, sizeof(buf), " (%.1f mm2)", b);
        *dbg += buf;
    }
    return true;
}

} // namespace

float GreyImage::at(double u, double v) const
{
    if (empty()) return 0.f;
    const double x = std::clamp(u, 0., 1.) * (w - 1), y = (1. - std::clamp(v, 0., 1.)) * (h - 1);
    const int    x0 = int(x), y0 = int(y), x1 = std::min(x0 + 1, w - 1), y1 = std::min(y0 + 1, h - 1);
    const float  tx = float(x - x0), ty = float(y - y0);
    auto G = [&](int i, int j) { return g[size_t(j) * size_t(w) + size_t(i)]; };
    return (G(x0, y0) * (1 - tx) + G(x1, y0) * tx) * (1 - ty) + (G(x0, y1) * (1 - tx) + G(x1, y1) * tx) * ty;
}

size_t curve_points_on(const indexed_triangle_set &part, const std::vector<Vec3d> &curve, double tol)
{
    if (part.indices.empty()) return 0;
    const AABBMesh aabb(part);
    size_t n = 0;
    for (const Vec3d &p : curve)
        n += aabb.squared_distance(p) <= tol * tol;
    return n;
}

using ZonePicker = std::function<bool(const indexed_triangle_set &, std::vector<char> &, std::vector<char> &, std::string &, std::string *, bool)>;

// The work after the zone is known is the same for a Surface shape and a painted mask: `near_pts` = what the zone is
// around (for the split-first box), `pick` = how the zone is found (`loose` = the Round pre-pass on the coarse mesh).
// `outline` = the Surface shape's line, to cut the zone along it (nullptr for a painted mask: its edge is kept as painted).
static double rust_value(const Params &p, const Vec3d &q);
static Result apply_impl(const indexed_triangle_set &part, const std::vector<Vec3d> &near_pts, const ZonePicker &pick, const Params &p, const std::vector<Vec3d> *outline)
{
    Result r;
    r.mesh        = part;
    r.tris_before = part.indices.size();
    // NEOTKO_SURFACE_TAG 20-nov (skull03, "Apply breaks the object"): many meshes come unwelded, with two copies of
    // a vertex at the very same point along seams (the skull: 40,040 of them, 78,992 open edges, 0 once welded).
    // Each side of a seam moved on its own (its own normal, its own Round and Detail), so the seam tore open
    // into flaps (3,578 real cracks after a knit). Weld exact duplicates first; faces keep their order, only the
    // vertex indices change. Not if welding would make an edge shared by more than two faces (shells that only
    // touch): then it stays as it was.
    {
        auto count_nonmanifold = [](const indexed_triangle_set &its) {
            std::unordered_map<uint64_t, int> e;
            e.reserve(its.indices.size() * 3);
            size_t n = 0;
            for (const auto &t : its.indices)
                for (int i = 0; i < 3; ++i) {
                    uint32_t a = uint32_t(t[i]), b = uint32_t(t[(i + 1) % 3]);
                    if (a > b) std::swap(a, b);
                    if (++e[(uint64_t(a) << 32) | b] == 3) ++n;
                }
            return n;
        };
        indexed_triangle_set welded = r.mesh;
        const int merged = its_merge_vertices(welded, false);
        if (merged > 0) {
            if (count_nonmanifold(welded) <= count_nonmanifold(r.mesh)) {
                r.mesh = std::move(welded);
                r.log += " welded " + std::to_string(merged) + " duplicate vertices;";
            } else
                r.log += " not welded (it would join shells at an edge);";
        }
    }
    std::vector<char> zone, border;
    auto go_on = [&](int pct) {
        if (!p.progress || p.progress(pct)) return true;
        r.error = "stopped (Cancel)";
        return false;
    };
    if (!go_on(0)) return r;
    if (p.round && p.detail > 0.) {
        // Loop on the zone as it is: only the original facets know the shape to round into.
        std::string zerr;
        if (pick(r.mesh, zone, border, zerr, nullptr, true)) {
            int passes = 0;
            for (; passes < 6; ++passes) {
                // stop when 90 % of the zone's edges are under Detail (the worst one, a sliver, would ask for
                // one pass more and 4x the triangles)
                std::vector<float> len;
                for (size_t f = 0; f < r.mesh.indices.size(); ++f)
                    if (zone[f])
                        for (int i = 0; i < 3; ++i)
                            len.push_back((r.mesh.vertices[r.mesh.indices[f][i]] - r.mesh.vertices[r.mesh.indices[f][(i + 1) % 3]]).norm());
                if (len.empty()) break;
                std::nth_element(len.begin(), len.begin() + len.size() * 9 / 10, len.end());
                if (len[len.size() * 9 / 10] <= float(p.detail)) break;
                if (loop_pass(r.mesh, zone, std::min(p.max_tris, p.round_tris)) < 0) { r.detail_capped = true; break; }
                if (!go_on(5 + 4 * passes)) return r;
            }
            char buf[120];
            std::snprintf(buf, sizeof(buf), " round: %d Butterfly passes, %zu -> %zu tris", passes, r.tris_before, r.mesh.indices.size());
            r.log += buf;
        } else
            r.log += " round: skipped (" + zerr + ")";
    }
    if (p.detail > 0.) {
        // Split first, around the shape (its box + a margin): on a flat wall made of a few big triangles the
        // whole shape sits inside them and there is nothing to tell inside from outside yet (19-nov, the chest).
        Vec3d lo = near_pts.front(), hi = near_pts.front();
        for (const Vec3d &q : near_pts) { lo = lo.cwiseMin(q); hi = hi.cwiseMax(q); }
        const double mg = std::max(1., p.detail * 2.);
        lo -= Vec3d::Constant(mg); hi += Vec3d::Constant(mg);
        // one split pass at a time, the faces near the shape picked again each pass: the halves of a big
        // triangle that fall away from the shape stop splitting (a 100 mm wall stays a few faces).
        size_t nn = 0;
        for (int pass = 0; pass < 40; ++pass) {
            std::vector<char> near(r.mesh.indices.size(), 0);
            nn = 0;
            for (size_t f = 0; f < r.mesh.indices.size(); ++f) {
                Vec3d a = r.mesh.vertices[r.mesh.indices[f][0]].cast<double>(), b = a;
                for (int i = 1; i < 3; ++i) { const Vec3d q = r.mesh.vertices[r.mesh.indices[f][i]].cast<double>(); a = a.cwiseMin(q); b = b.cwiseMax(q); }
                near[f] = (a.array() <= hi.array()).all() && (b.array() >= lo.array()).all();
                nn += near[f];
            }
            const int st = subdivide(r.mesh, near, p.detail, p.max_tris, 1);
            if (st < 0) { r.detail_capped = true; break; }
            if (st == 0) break;
            if (!go_on(std::min(45, 30 + pass))) return r;
        }
        char buf[160];
        std::snprintf(buf, sizeof(buf), " detail %.2f: %zu faces near the shape, %zu -> %zu tris%s", p.detail, nn, r.tris_before, r.mesh.indices.size(), r.detail_capped ? " CAPPED" : "");
        r.log += buf;
    }
    if (!go_on(50)) return r;
    if (!pick(r.mesh, zone, border, r.error, &r.log, false))
        return r;
    if (!go_on(60)) return r;
    std::vector<double> drawn;   // Clean edges: the drawing at each corner, measured before the cuts, and its normal
    std::vector<Vec3d>  way;
    if (p.clean && p.kind != Kind::Smooth && p.detail > 0.) {
        const bool texture = p.kind == Kind::Texture;
        const Cleaner::Field field = [&p, texture](const Vec3d &q, const Vec3d &n) { return texture ? std::max(0., texture_value(p, q, n)) : rust_value(p, q); };
        // the zone taken as seen from the shape has no line on this surface to cut along
        const bool by_view = r.log.find("zone as seen from the shape") != std::string::npos;
        const bool has = !texture || (p.pattern >= 0 && p.pattern < SurfacePatterns::count()) || (p.image != nullptr && !p.image->empty());
        if (has) clean_zone(r.mesh, zone, border, by_view ? nullptr : outline, field, texture ? p.depth : p.rust_depth, p.detail, std::min(p.max_tris, r.mesh.indices.size() + p.clean_tris), drawn, way, go_on, r.log);
        if (!r.error.empty()) return r;
    }
    for (size_t f = 0; f < zone.size(); ++f)
        if (zone[f]) r.zone_faces.push_back(int(f));
    indexed_triangle_set &m = r.mesh;
    const size_t nv = m.vertices.size(), nf = m.indices.size();
    r.tris_after = nf;
    // free = in a zone face and in no outside face
    std::vector<char> in(nv, 0), out(nv, 0);
    for (size_t f = 0; f < nf; ++f)
        for (int i = 0; i < 3; ++i) (zone[f] ? in : out)[m.indices[f][i]] = 1;
    std::vector<std::vector<int>> adj(nv);
    for (size_t f = 0; f < nf; ++f) {
        if (!zone[f]) continue;
        ++r.zone_tris;
        for (int i = 0; i < 3; ++i) {
            const int a = m.indices[f][i], b = m.indices[f][(i + 1) % 3];
            adj[a].push_back(b); adj[b].push_back(a);
        }
    }
    for (auto &a : adj) { std::sort(a.begin(), a.end()); a.erase(std::unique(a.begin(), a.end()), a.end()); }
    // distance inside the zone from its edge (fixed vertices and the faces the curve crosses), along edges
    std::vector<double> dist(nv, 1e30);
    using QE = std::pair<double, int>;
    std::priority_queue<QE, std::vector<QE>, std::greater<QE>> pq;
    for (size_t f = 0; f < nf; ++f)
        if (border[f])
            for (int i = 0; i < 3; ++i) { const int v = m.indices[f][i]; if (dist[v] > 0.) { dist[v] = 0.; pq.push({ 0., v }); } }
    for (size_t v = 0; v < nv; ++v)
        if (in[v] && out[v] && dist[v] > 0.) { dist[v] = 0.; pq.push({ 0., int(v) }); }
    while (!pq.empty()) {
        auto [d, v] = pq.top(); pq.pop();
        if (d > dist[v]) continue;
        for (int w : adj[v]) {
            const double nd = d + (m.vertices[v] - m.vertices[w]).cast<double>().norm();
            if (nd < dist[w]) { dist[w] = nd; pq.push({ nd, w }); }
        }
    }
    std::vector<double> wgt(nv, 0.);
    std::vector<int>    free_v;
    for (size_t v = 0; v < nv; ++v) {
        if (!in[v] || out[v]) continue;
        const double t = p.blend > 1e-6 ? std::clamp(dist[v] / p.blend, 0., 1.) : (dist[v] > 0. ? 1. : 0.);
        wgt[v] = t * t * (3. - 2. * t);
        if (wgt[v] > 0.) free_v.push_back(int(v));
    }
    r.zone_verts = free_v.size();
    if (free_v.empty()) { r.error = "the zone is too small (try a smaller Detail or Edge blend)"; return r; }

    const std::vector<Vec3f> before = m.vertices;
    auto normals = [&]() {
        std::vector<Vec3d> n(nv, Vec3d::Zero());
        for (size_t f = 0; f < nf; ++f) {
            const auto &t = m.indices[f];
            const Vec3d a = m.vertices[t[0]].cast<double>(), b = m.vertices[t[1]].cast<double>(), c = m.vertices[t[2]].cast<double>();
            const Vec3d fn = (b - a).cross(c - a);   // area weighted
            for (int i = 0; i < 3; ++i) n[t[i]] += fn;
        }
        for (Vec3d &v : n) if (v.squaredNorm() > 1e-30) v.normalize();
        return n;
    };

    // Clean edges: a face that would come out turned over (a steep wall between corners a hair apart, each leaning its own way)
    // makes its corners lean alike, and, if that is not enough, rise alike.
    if (!way.empty()) {
        const double depth = p.kind == Kind::Texture ? p.depth : -p.rust_depth;
        size_t folded = 0, first = 0;
        for (int it = 0; it < 40; ++it) {
            std::vector<int> bad;
            auto moved = [&](int v) { return Vec3d(m.vertices[v].cast<double>() + way[v] * (std::max(0., drawn[v]) * depth * wgt[v])); };
            for (size_t f = 0; f < nf; ++f) {
                if (!zone[f]) continue;
                const auto &t = m.indices[f];
                if (drawn[t[0]] == drawn[t[1]] && drawn[t[1]] == drawn[t[2]] && way[t[0]] == way[t[1]] && way[t[1]] == way[t[2]]) continue;
                const Vec3d a = m.vertices[t[0]].cast<double>(), n0 = (m.vertices[t[1]].cast<double>() - a).cross(m.vertices[t[2]].cast<double>() - a);
                const Vec3d b = moved(t[0]), n1 = (moved(t[1]) - b).cross(moved(t[2]) - b);
                if (n0.dot(n1) <= 0.02 * n0.squaredNorm()) bad.push_back(int(f));
            }
            folded = bad.size();
            if (it == 0) first = folded;
            if (bad.empty()) break;
            for (int f : bad) {
                const auto &t = m.indices[f];
                const Vec3d s = way[t[0]] + way[t[1]] + way[t[2]];
                if (s.squaredNorm() > 1e-12) for (int i = 0; i < 3; ++i) way[t[i]] = s.normalized();
                if (it >= 4) { const double g = (drawn[t[0]] + drawn[t[1]] + drawn[t[2]]) / 3.; for (int i = 0; i < 3; ++i) drawn[t[i]] = g; }
            }
        }
        if (first > 0) { char b[80]; std::snprintf(b, sizeof(b), " folds %zu -> %zu", first, folded); r.log += b; }
    }

    if (p.kind == Kind::Smooth) {
        std::unique_ptr<AABBMesh> orig;
        if (p.keep) orig = std::make_unique<AABBMesh>(part);
        std::vector<Vec3f> nxt(nv);
        // 19-nov, four tries measured (docs/WIP/SURFACE_EFFECTS_REVISION.md §5): Taubin barely moved; HC holds
        // on to the original; thin plate and plain passes both flatten a dome. Kept: plain passes (they clean
        // Rust best, roughness 0.090 -> 0.026) + the zone pushed back out along the normals by its mean sink.
        // Rounding BIG facets needs a smooth subdivision instead (pending). Keep = teeth only.
        const std::vector<Vec3f> o = m.vertices;
        const auto n0 = normals();
        for (int it = 0; it < std::max(1, p.strength); ++it) {
            for (int v : free_v) {
                Vec3d c = Vec3d::Zero();
                for (int w : adj[v]) c += m.vertices[w].cast<double>();
                c /= double(adj[v].size());
                const Vec3d q = m.vertices[v].cast<double>();
                nxt[v] = (q + (c - q) * (0.6 * wgt[v])).cast<float>();
            }
            for (int v : free_v) m.vertices[v] = nxt[v];
            if (!go_on(65 + 30 * it / std::max(1, p.strength))) return r;
            if (orig) {
                for (int v : free_v) {
                    int i; Vec3d c;
                    const Vec3d qv = m.vertices[v].cast<double>();
                    if (orig->squared_distance(qv, i, c) < 0.09)   // within 0.3 mm
                        m.vertices[v] = (qv + (c - qv) * (0.3 * wgt[v])).cast<float>();
                }
            }
        }
        double sw = 0., sd = 0.;
        for (int v : free_v) { sd += wgt[v] * (m.vertices[v] - o[v]).cast<double>().dot(n0[v]); sw += wgt[v] * wgt[v]; }
        const double back = sw > 0. ? -sd / sw : 0.;
        for (int v : free_v) m.vertices[v] = (m.vertices[v].cast<double>() + n0[v] * (back * wgt[v])).cast<float>();
        char bb[80]; std::snprintf(bb, sizeof(bb), " smooth pushed back %.3f mm", back); r.log += bb;
    } else if (p.kind == Kind::Texture) {
        const bool use_pattern = p.pattern >= 0 && p.pattern < SurfacePatterns::count();
        if (!use_pattern && (p.image == nullptr || p.image->empty())) { r.error = "no image loaded"; return r; }
        const auto n = way.empty() ? normals() : way;
        for (int v : free_v) {
            const Vec3d  q = m.vertices[v].cast<double>();
            const double g = drawn.empty() ? texture_value(p, q, n[v]) : drawn[v];
            if (g < 0.) continue;
            m.vertices[v] = (q + n[v] * (g * p.depth * wgt[v])).cast<float>();
        }
    } else {   // Rust
        const auto n = way.empty() ? normals() : way;
        for (int v : free_v) {
            const Vec3d  q = m.vertices[v].cast<double>();
            const double s = drawn.empty() ? rust_value(p, q) : drawn[v];
            if (s > 0.) m.vertices[v] = (q - n[v] * (p.rust_depth * s * wgt[v])).cast<float>();
        }
    }
    if (!go_on(95)) return r;
    r.flat = before;
    for (int v : free_v) r.max_move = std::max(r.max_move, double((m.vertices[v] - before[v]).norm()));
    r.open_edges = its_num_open_edges(m);
    char buf[160];
    std::snprintf(buf, sizeof(buf), " zone %zu tris / %zu free verts, max move %.3f mm, open edges %zu", r.zone_tris, r.zone_verts, r.max_move, r.open_edges);
    r.log += buf;
    return r;
}

// How deep Rust bites at a point: 0..1 of Depth.
static double rust_value(const Params &p, const Vec3d &q)
{
    const double amt = std::clamp(p.amount, 0.01, 1.);
    const double t   = (fbm(q / std::max(p.pit, 0.05), p.seed) - (1. - amt)) / amt;   // only the top `amount` of the noise pits
    if (t <= 0.) return 0.;
    const double s = std::min(1., t * 3.);   // steep pit wall, flat-ish bottom
    return s * s * (3. - 2. * s);
}

double texture_value(const Params &p, const Vec3d &q, const Vec3d &n)
{
    const bool use_pattern = p.pattern >= 0 && p.pattern < SurfacePatterns::count();
    if (!use_pattern && (p.image == nullptr || p.image->empty())) return -1.;
    const double size = std::max(p.size, 0.1);
    // 20-nov: Rotate turns the texture in its plane, about the centre of the shape
    const double ca = std::cos(p.angle * M_PI / 180.), sa = std::sin(p.angle * M_PI / 180.);
    // one projection: (a, b) = the point's two coordinates on the plane, mm from the centre
    auto one = [&](double a0, double b0) -> double {
        const double a = ca * a0 + sa * b0, b = -sa * a0 + ca * b0;
        if (use_pattern)   // one motif = Size; the continuous ones go on without seams, a stamp is laid once
            return SurfacePatterns::eval(p.pattern, 2. * a / size, 2. * b / size);
        double u = a / size + 0.5, w = b / size + 0.5;
        if (p.tile) { u -= std::floor(u); w -= std::floor(w); }
        else if (u < 0. || u > 1. || w < 0. || w > 1.) return -1.;
        return double(p.image->at(u, w));
    };
    double g;
    const Vec3d d = q - p.centre;
    if (p.triplanar) {
        // 20-nov: X, Y and Z projections blended by |normal|^4 (the usual triplanar weights: a face looking along
        // one axis takes that one alone, a 45 degree slope a soft mix of two)
        const Vec3d  a = n.cwiseAbs();
        const double w[3] = { std::pow(a.x(), 4.), std::pow(a.y(), 4.), std::pow(a.z(), 4.) };
        const double g3[3] = { one(d.y(), d.z()), one(d.x(), d.z()), one(d.x(), d.y()) };
        double sw = 0., sg = 0.;
        for (int i = 0; i < 3; ++i)
            if (g3[i] >= 0.) { sw += w[i]; sg += w[i] * g3[i]; }
        if (sw <= 1e-12) return -1.;
        g = sg / sw;
    } else {
        const Vec3d nrm = p.dir.squaredNorm() > 1e-20 ? Vec3d(p.dir.normalized()) : Vec3d::UnitZ();
        Vec3d up = p.up - nrm * p.up.dot(nrm);
        up = up.squaredNorm() > 1e-20 ? Vec3d(up.normalized()) : Vec3d(nrm.cross(Vec3d::UnitX()).normalized());
        const Vec3d rt = up.cross(nrm).normalized();
        g = one(rt.dot(d), up.dot(d));
        if (g < 0.) return -1.;
    }
    return p.invert ? 1. - g : g;
}

bool mask_frame(const indexed_triangle_set &mask, Params &p)
{
    Vec3d  c = Vec3d::Zero(), n = Vec3d::Zero();
    double area = 0.;
    for (const auto &t : mask.indices) {
        const Vec3d a = mask.vertices[t[0]].cast<double>(), b = mask.vertices[t[1]].cast<double>(), d = mask.vertices[t[2]].cast<double>();
        const Vec3d cr = (b - a).cross(d - a);
        const double ar = 0.5 * cr.norm();
        c += ar * (a + b + d) / 3.; n += cr; area += ar;
    }
    if (area <= 0.) return false;
    p.centre = c / area;
    p.dir    = n.squaredNorm() > 1e-20 ? Vec3d(n.normalized()) : Vec3d::UnitZ();
    p.up     = std::abs(p.dir.z()) < 0.9 ? Vec3d::UnitZ() : Vec3d::UnitY();
    return true;
}

Result apply(const indexed_triangle_set &part, const std::vector<Vec3d> &curve, const Params &p)
{
    if (curve.size() < 3) { Result r; r.mesh = part; r.error = "the shape has too few points"; return r; }
    return apply_impl(part, curve, [&](const indexed_triangle_set &m, std::vector<char> &z, std::vector<char> &b, std::string &e, std::string *d, bool) {
        return pick_zone(m, curve, p, z, b, e, d);
    }, p, &curve);
}

// NEOTKO_SURFACE_TAG (20-nov) — the zone is a painted mask (sub-facets of the painter picked by the user).
Result apply_mask(const indexed_triangle_set &part, const indexed_triangle_set &mask, const Params &p0)
{
    Result r;
    if (mask.indices.empty()) { r.mesh = part; r.error = "no painted area picked"; return r; }
    // the mask's own frame for Texture: area-weighted centre and mean normal
    Params p = p0;
    if (!mask_frame(mask, p)) { r.mesh = part; r.error = "the painted area is empty"; return r; }
    double area = 0.;
    for (const auto &t : mask.indices)
        area += 0.5 * (mask.vertices[t[1]] - mask.vertices[t[0]]).cross(mask.vertices[t[2]] - mask.vertices[t[0]]).norm();
    std::vector<Vec3d> pts;
    pts.reserve(mask.vertices.size());
    for (const Vec3f &v : mask.vertices) pts.push_back(v.cast<double>());
    const AABBMesh aabb(mask);
    const double   tol = 0.02 + 0.25 * std::max(0., p.detail);
    auto on_mask = [&](const Vec3f &v) { return aabb.squared_distance(v.cast<double>()) <= tol * tol; };
    char buf[120];
    std::snprintf(buf, sizeof(buf), " mask %zu tris %.1f mm2", mask.indices.size(), area);
    Result out = apply_impl(part, pts, [&](const indexed_triangle_set &m, std::vector<char> &z, std::vector<char> &b, std::string &e, std::string *d, bool loose) {
        const size_t nf = m.indices.size();
        z.assign(nf, 0); b.assign(nf, 0);
        size_t nz = 0;
        for (size_t f = 0; f < nf; ++f) {
            const auto &t = m.indices[f];
            const bool  c0 = on_mask(m.vertices[t[0]]), c1 = on_mask(m.vertices[t[1]]), c2 = on_mask(m.vertices[t[2]]);
            const bool  cc = on_mask((m.vertices[t[0]] + m.vertices[t[1]] + m.vertices[t[2]]) / 3.f);
            // 20-nov: always by the centre. Taking any face it touches (as a Surface shape does for Round) put the
            // side walls of a painted cube top into the zone and Round blew the box up.
            (void)loose;
            bool inside = cc;
            // 2_52, Clean edges: nor the sliver of a side that turns away from the painting, though it is within `tol` of it
            // (a painted side of a cube took 0.07 mm of the four next to it)
            if (inside && p.clean) {
                int i = -1; Vec3d c;
                aabb.squared_distance(((m.vertices[t[0]] + m.vertices[t[1]] + m.vertices[t[2]]) / 3.f).cast<double>(), i, c);
                if (i >= 0) {
                    const auto &k = mask.indices[size_t(i)];
                    const Vec3d a = (mask.vertices[k[1]] - mask.vertices[k[0]]).cast<double>().cross((mask.vertices[k[2]] - mask.vertices[k[0]]).cast<double>());
                    const Vec3d b = (m.vertices[t[1]] - m.vertices[t[0]]).cast<double>().cross((m.vertices[t[2]] - m.vertices[t[0]]).cast<double>());
                    inside = a.dot(b) > 0.5 * a.norm() * b.norm();
                }
            }
            if (!inside) continue;
            z[f] = 1; ++nz;
            b[f] = !(c0 && c1 && c2);
        }
        if (d) { char bb[80]; std::snprintf(bb, sizeof(bb), " zone from paint: %zu faces", nz); *d += bb; }
        if (nz == 0) { e = "the painted area is not on this part"; return false; }
        return true;
    }, p, nullptr);
    out.log = std::string(buf) + out.log;
    return out;
}

} // namespace SurfaceEffects
} // namespace Slic3r
