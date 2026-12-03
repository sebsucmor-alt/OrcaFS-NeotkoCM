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
    for (size_t f = 0; f < nf; ++f) {
        const stl_triangle_vertex_indices t = its.indices[f];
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
static Result apply_impl(const indexed_triangle_set &part, const std::vector<Vec3d> &near_pts, const ZonePicker &pick, const Params &p)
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
        const auto n = normals();
        for (int v : free_v) {
            const Vec3d  q = m.vertices[v].cast<double>();
            const double g = texture_value(p, q, n[v]);
            if (g < 0.) continue;
            m.vertices[v] = (q + n[v] * (g * p.depth * wgt[v])).cast<float>();
        }
    } else {   // Rust
        const auto   n     = normals();
        const double pit   = std::max(p.pit, 0.05);
        const double amt   = std::clamp(p.amount, 0.01, 1.);
        for (int v : free_v) {
            const Vec3d  q = m.vertices[v].cast<double>();
            const double f = fbm(q / pit, p.seed);
            const double t = (f - (1. - amt)) / amt;   // only the top `amount` of the noise pits
            if (t <= 0.) continue;
            const double s = std::min(1., t * 3.);   // steep pit wall, flat-ish bottom
            m.vertices[v] = (q - n[v] * (p.rust_depth * s * s * (3. - 2. * s) * wgt[v])).cast<float>();
        }
    }
    if (!go_on(95)) return r;
    for (int v : free_v) r.max_move = std::max(r.max_move, double((m.vertices[v] - before[v]).norm()));
    r.open_edges = its_num_open_edges(m);
    char buf[160];
    std::snprintf(buf, sizeof(buf), " zone %zu tris / %zu free verts, max move %.3f mm, open edges %zu", r.zone_tris, r.zone_verts, r.max_move, r.open_edges);
    r.log += buf;
    return r;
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
    }, p);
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
            const bool  inside = cc;
            if (!inside) continue;
            z[f] = 1; ++nz;
            b[f] = !(c0 && c1 && c2);
        }
        if (d) { char bb[80]; std::snprintf(bb, sizeof(bb), " zone from paint: %zu faces", nz); *d += bb; }
        if (nz == 0) { e = "the painted area is not on this part"; return false; }
        return true;
    }, p);
    out.log = std::string(buf) + out.log;
    return out;
}

} // namespace SurfaceEffects
} // namespace Slic3r
