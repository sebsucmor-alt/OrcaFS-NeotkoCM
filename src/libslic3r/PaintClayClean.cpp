// NEOTKO_CLAY_TAG — Clean Clay (2_52, 22-dic-2026). Brought from the Editor lab (EDITOR_GITHUB/Sources/CharmCore/ClayLimpio.hpp,
// docs/editor/texto-superficie.md there). clay::bake splits the OBJECT's triangles until they fit the shape, so the top of a letter
// was made of triangles that knew nothing about it: teeth on the ridges, and Dome met the surface at a tangent (hairs).
// Here the mesh comes from the SHAPE, like a contour map: its exact outline and the outlines inside it at each height, joined by
// a constrained Delaunay and laid on the surface. It is split further only where the surface or the ridge asks for it.
// Good while the surface under the shape, seen from the card, is one continuous skin. When it is not (a jump, a hole, a colour
// on another's step) it returns an empty mesh and the caller goes on with clay::bake, as always.
#include "PaintClay.hpp"

#include "AABBMesh.hpp"
#include "ClipperUtils.hpp"
#include "Triangulation.hpp"

#include <map>
#include <set>

namespace Slic3r {

namespace {

using clay::V2;
using clay::V3;

constexpr double RIM = 0.05;   // mm: the edge is never flush, so the cut is made by the letter's wall and not by two skins grazing

// Splits triangles by their edges (both faces of an edge split it alike: no T joints) where `longer` says so. One round.
template<class F> bool split_round(clay::Mesh &r, F longer)
{
    std::map<std::pair<int, int>, int> mid;
    auto half = [&](int a, int b) {
        const auto k  = std::make_pair(std::min(a, b), std::max(a, b));
        auto       it = mid.find(k);
        if (it != mid.end()) return it->second;
        const int i = int(r.v.size());
        r.v.push_back((r.v[a] + r.v[b]) * 0.5);
        mid[k] = i;
        return i;
    };
    std::vector<clay::Tri> nf;
    nf.reserve(r.f.size() * 2);
    bool any = false;
    for (const clay::Tri &t : r.f) {
        // asked with the ends in a fixed order, so both faces of an edge get the same answer
        auto ask = [&](int a, int b) { return longer(std::min(a, b), std::max(a, b)); };
        const bool e0 = ask(t[0], t[1]), e1 = ask(t[1], t[2]), e2 = ask(t[2], t[0]);
        const int  n  = int(e0) + int(e1) + int(e2);
        if (n == 0) { nf.push_back(t); continue; }
        any = true;
        if (n == 3) {
            const int ab = half(t[0], t[1]), bc = half(t[1], t[2]), ca = half(t[2], t[0]);
            nf.push_back({ t[0], ab, ca }); nf.push_back({ ab, t[1], bc }); nf.push_back({ ca, bc, t[2] }); nf.push_back({ ab, bc, ca });
            continue;
        }
        int  a = t[0], b = t[1], c = t[2];
        bool x0 = e0, x1 = e1, x2 = e2;
        for (int g = 0; g < 3; ++g) {
            if ((n == 1 && x0) || (n == 2 && !x2)) break;
            std::swap(a, b); std::swap(b, c);
            const bool y = x0; x0 = x1; x1 = x2; x2 = y;
        }
        if (n == 1) { const int ab = half(a, b); nf.push_back({ a, ab, c }); nf.push_back({ ab, b, c }); }
        else { const int ab = half(a, b), bc = half(b, c); nf.push_back({ ab, b, bc }); nf.push_back({ a, ab, bc }); nf.push_back({ a, bc, c }); }
    }
    r.f.swap(nf);
    return any;
}

// The band between two outlines (outer ones as they are, inner ones turned round), triangulated. `ids` = loops of indices into v.
bool fill_band(const std::vector<V3> &v, const std::vector<std::vector<int>> &outer, const std::vector<std::vector<int>> &inner, std::vector<clay::Tri> &out)
{
    Points                   pts;
    std::vector<int>         of;
    Triangulation::HalfEdges edges;
    auto add = [&](const std::vector<int> &loop, bool turn) {
        const uint32_t o = uint32_t(pts.size()), n = uint32_t(loop.size());
        for (uint32_t i = 0; i < n; ++i) {
            const int k = loop[turn ? n - 1 - i : i];
            pts.emplace_back(coord_t(std::llround(v[k].x / SCALING_FACTOR)), coord_t(std::llround(v[k].y / SCALING_FACTOR)));
            of.push_back(k);
            edges.push_back({ o + i, o + (i + 1) % n });
        }
    };
    for (const auto &l : outer) add(l, false);
    for (const auto &l : inner) add(l, true);
    if (pts.size() < 3) return false;
    {   // the triangulator needs every point on its own
        Points q = pts;
        std::sort(q.begin(), q.end());
        if (std::adjacent_find(q.begin(), q.end()) != q.end()) return false;
    }
    std::sort(edges.begin(), edges.end());
    for (const Vec3i32 &t : Triangulation::triangulate(pts, edges)) {
        for (int i = 0; i < 3; ++i)
            if (t[i] < 0 || size_t(t[i]) >= of.size()) return false;   // two outlines crossed
        out.push_back({ of[size_t(t[0])], of[size_t(t[1])], of[size_t(t[2])] });
    }
    return true;
}

} // namespace

clay::Mesh paint_clay_bake_clean(const AABBMesh &aabb, const clay::Card &card, const std::vector<clay::Ring> &rings, const clay::Params &p, clay::Log &log)
{
    auto stop = [&p]() { return p.cancelled && p.cancelled(); };
    if (p.through || !p.anchor.empty() || p.zones.size() > 1 || p.follow_surface > 0 || p.stretch_max > 0)
        return {};
    const double height = p.zones.size() == 1 && !p.zone_height.empty() ? p.zone_height.front() : p.height;
    if (height <= 0.) return {};

    // The surface as the card sees it: the first thing a ray meets.
    const Vec3d  D(card.d.x, card.d.y, card.d.z), R(card.right.x, card.right.y, card.right.z), U(card.up.x, card.up.y, card.up.z), C(card.c.x, card.c.y, card.c.z);
    const Vec3d  eye(card.eye.x, card.eye.y, card.eye.z);
    double       far = 10.;
    for (const Vec3f &q : aabb.vertices()) far = std::max(far, D.dot(q.cast<double>() - C) + 10.);
    // A ray that runs exactly along an edge or a corner of the mesh touches no face (a letter centred on a cylinder does it all the
    // time) and would go on to the far wall: every ray is aimed a few nanometres aside, and a miss is tried again further aside.
    auto look = [&](double u, double v, V3 &P) {
        for (int k = 0; k < 4; ++k) {
            const double o = 1.37e-5 * (1 << (3 * k)), a = 0.7 + 2.4 * k;
            const Vec3d  at = C + R * (u + o * std::cos(a)) + U * (v + o * std::sin(a));
            const Vec3d  from = card.persp ? eye : Vec3d(at + D * far), dir = card.persp ? Vec3d((at - eye).normalized()) : Vec3d(-D);
            const AABBMesh::hit_result h = aabb.query_ray_hit(from, dir);
            if (!h.is_hit()) continue;
            const Vec3d q = from + dir * h.distance();
            P = { q.x(), q.y(), q.z() };
            return true;
        }
        return false;
    };

    // 1. The shape, clean and by islands (each outer outline with its holes).
    Polygons dirty;
    for (const clay::Ring &r : rings) {
        Polygon q;
        for (const V2 &w : r) q.points.emplace_back(coord_t(std::llround(w.x / SCALING_FACTOR)), coord_t(std::llround(w.y / SCALING_FACTOR)));
        if (q.points.size() >= 3) dirty.push_back(std::move(q));
    }
    const ExPolygons islands = union_ex(dirty, ClipperLib::pftEvenOdd);
    const bool       flat = p.profile == clay::Profile::Flat, dome = p.profile == clay::Profile::Dome;
    clay::Mesh          m;   // v = (u, v, distance to the edge), later (u, v, height)
    std::vector<double> H;
    for (const ExPolygon &isl0 : islands) {
        if (stop()) return {};
        ++log.islands;
        const double area = isl0.area() * SCALING_FACTOR * SCALING_FACTOR;
        if (area < p.min_island_mm2) { ++log.islands_dropped; continue; }
        // Points closer than 0.002 mm say nothing, and one that lies on another (an outline touching itself) moves a hair inwards.
        auto tidy = [&](ExPolygons ex, double tol) {
            std::vector<Points> loops;
            std::set<Point>     seen;
            for (ExPolygon &e : ex) {
                auto one = [&](Polygon &q) {
                    q.douglas_peucker(tol / SCALING_FACTOR);
                    if (q.points.size() < 3) return;
                    const size_t n = q.points.size();
                    for (size_t i = 0; i < n; ++i)
                        if (!seen.insert(q.points[i]).second) {
                            const Vec2d a = (q.points[(i + n - 1) % n] + q.points[(i + 1) % n]).cast<double>() * 0.5 - q.points[i].cast<double>();
                            const double l = std::max(a.norm(), 1.);
                            q.points[i] += Point(coord_t(a.x() / l * 5000.), coord_t(a.y() / l * 5000.));
                            seen.insert(q.points[i]);
                        }
                    loops.push_back(q.points);
                };
                one(e.contour);
                for (Polygon &h : e.holes) one(h);
            }
            return loops;
        };
        auto inset = [&](double d) { return offset_ex(isl0, float(-d / SCALING_FACTOR), ClipperLib::jtRound, 0.003 / SCALING_FACTOR); };
        double lo = 0., hi = std::sqrt(area) + 0.01;
        for (int i = 0; i < 16; ++i) { const double x = 0.5 * (lo + hi); (inset(x).empty() ? hi : lo) = x; }
        const double dmax = std::max(lo, 1e-3), fall = dome ? dmax : std::max(p.falloff, 1e-6);
        auto rise = [&](double d) {
            const double t = std::clamp(d / fall, 0., 1.);
            return height * (flat ? 1. : p.profile == clay::Profile::Chamfer ? t : dome ? t * (2. - t) : std::sqrt(std::max(0., 1. - (1. - t) * (1. - t))));
        };
        // 2. The contour lines.
        std::vector<double> level { 0. };
        if (!flat) {
            const double top = std::min(fall, dmax);
            std::vector<double> t;
            if (dome) { const int n = std::clamp(int(std::ceil(dmax / 0.15)), 5, 14); for (int i = 1; i <= n; ++i) t.push_back(i / (n + 0.4)); }
            else if (p.profile == clay::Profile::Chamfer) { if (dmax < fall) for (double x : { 0.35, 0.7, 0.93 }) t.push_back(x * dmax / fall); else t.push_back(1.); }
            else for (int i = 1; i <= 7; ++i) t.push_back(1. - std::cos(i * M_PI / 14.));
            for (double x : t)
                if (x * fall < top * 0.985 || (x >= 1. - 1e-9 && dmax > fall * 1.02)) level.push_back(x * fall);
        }
        std::vector<std::vector<Points>> loops { tidy({ isl0 }, 0.002) };
        for (size_t i = 1; i < level.size(); ++i) {
            auto q = tidy(inset(level[i]), 0.0015);
            if (q.empty()) break;
            loops.push_back(std::move(q));
        }
        if (loops.front().empty()) continue;
        // Where the surface curves, more points on EVERY line: long slivers between two lines fold when laid on it.
        bool lost = false;
        for (auto &lv : loops)
            for (Points &q : lv) {
                Points o;
                std::function<void(V2, V2, int)> put = [&](V2 A, V2 B, int deep) {
                    const double l = std::hypot(A.x - B.x, A.y - B.y);
                    if (deep > 9 || l < 0.35 || lost) return;
                    V3 a, b, w;
                    if (!look(A.x, A.y, a) || !look(B.x, B.y, b)) { lost = true; return; }
                    bool cut = false;
                    for (double t : { 0.5, 0.27, 0.77 }) {
                        if (!look(A.x + (B.x - A.x) * t, A.y + (B.y - A.y) * t, w)) { lost = true; return; }
                        if (clay::len(w - (a * (1. - t) + b * t)) > 0.003) cut = true;
                    }
                    if (!cut) return;
                    const V2 M { 0.5 * (A.x + B.x), 0.5 * (A.y + B.y) };
                    put(A, M, deep + 1);
                    o.emplace_back(coord_t(std::llround(M.x / SCALING_FACTOR)), coord_t(std::llround(M.y / SCALING_FACTOR)));
                    put(M, B, deep + 1);
                };
                for (size_t i = 0; i < q.size(); ++i) {
                    const Point &a = q[i], &b = q[(i + 1) % q.size()];
                    o.push_back(a);
                    put({ a.x() * SCALING_FACTOR, a.y() * SCALING_FACTOR }, { b.x() * SCALING_FACTOR, b.y() * SCALING_FACTOR }, 0);
                }
                if (lost) return {};
                q.swap(o);
            }
        std::vector<std::vector<std::vector<int>>> id(loops.size());
        const int first = int(m.v.size());
        for (size_t k = 0; k < loops.size(); ++k)
            for (const Points &q : loops[k]) {
                std::vector<int> l;
                for (const Point &a : q) { l.push_back(int(m.v.size())); m.v.push_back({ a.x() * SCALING_FACTOR, a.y() * SCALING_FACTOR, level[k] }); }
                id[k].push_back(std::move(l));
            }
        for (size_t k = 0; k < loops.size(); ++k)
            if (!fill_band(m.v, id[k], k + 1 < loops.size() ? id[k + 1] : std::vector<std::vector<int>>(), m.f)) return {};
        // 3. The ridge, where both sides of a stroke meet: the edges that jump over it are split.
        std::vector<clay::Ring> shore;
        for (const Points &q : loops.front()) { clay::Ring r; for (const Point &a : q) r.push_back({ a.x() * SCALING_FACTOR, a.y() * SCALING_FACTOR }); shore.push_back(std::move(r)); }
        if (!flat)
            for (int round = 0; round < 4; ++round) {
                if (stop()) return {};
                const size_t before = m.v.size();
                split_round(m, [&](int a, int b) {
                    if (a < first || b < first) return false;
                    const V3 &A = m.v[a], &B = m.v[b];
                    const double l = std::hypot(A.x - B.x, A.y - B.y);
                    if (std::min(A.z, B.z) >= fall || l < 0.06 || (A.z == 0. && B.z == 0. && l < 0.12)) return false;
                    return std::abs(rise(clay::dist_to_edges(shore, { 0.5 * (A.x + B.x), 0.5 * (A.y + B.y) })) - 0.5 * (rise(A.z) + rise(B.z))) > std::max(0.008, 0.012 * height);
                });
                for (size_t i = before; i < m.v.size(); ++i) m.v[i].z = clay::dist_to_edges(shore, { m.v[i].x, m.v[i].y });
                if (m.v.size() == before) break;
            }
        H.resize(m.v.size());
        for (size_t i = size_t(first); i < m.v.size(); ++i) H[i] = rise(m.v[i].z);
    }
    if (m.f.empty()) return {};
    for (size_t i = 0; i < m.v.size(); ++i) m.v[i].z = H[i];

    // 4. Laid on the surface: what does not follow it is split.
    std::vector<V3> S;
    bool            lost = false;
    auto measure = [&]() { for (size_t i = S.size(); i < m.v.size(); ++i) { V3 q {}; if (!look(m.v[i].x, m.v[i].y, q)) lost = true; S.push_back(q); } };
    for (int round = 0; round < 9 && !lost; ++round) {
        if (stop()) return {};
        measure();
        if (!split_round(m, [&](int a, int b) {
                const V3 A = m.v[a], B = m.v[b];
                const double l = std::hypot(A.x - B.x, A.y - B.y);
                if (l < 0.1) return false;
                if (l > 4.) return true;
                for (double t : { 0.5, 0.27 }) {
                    V3 q;
                    if (!look(A.x + (B.x - A.x) * t, A.y + (B.y - A.y) * t, q)) { lost = true; return false; }
                    if (clay::len(q - (S[a] * (1. - t) + S[b] * t)) > 0.012) return true;
                }
                return false;
            })) break;
        if (m.f.size() > 3000000) return {};
    }
    measure();
    if (lost) return {};
    const size_t n = m.v.size();
    // on the card 1 mm is 1 mm; seen from an eye, more the further away
    auto spread = [&](const V3 &q) { return card.persp ? clay::len(q - card.eye) / std::max(clay::len(card.c - card.eye), 1e-9) : 1.; };
    for (const clay::Tri &t : m.f)
        for (int k = 0; k < 3; ++k) {
            const int a = t[k], b = t[(k + 1) % 3];
            if (clay::len(S[a] - S[b]) > 2.4 * spread(S[a]) * std::hypot(m.v[a].x - m.v[b].x, m.v[a].y - m.v[b].y) + 0.06) return {};   // a jump
        }

    // 5. The surface's normals (over +-0.4 mm: without its facets) and, raised, the smoothed base as in bake().
    std::vector<V3> N(n), P = S, T(n);
    for (size_t i = 0; i < n; ++i) {
        if ((i & 0xfff) == 0 && stop()) return {};
        const double u = m.v[i].x, v = m.v[i].y, h = 0.4;
        const V3     look_v = card.view(S[i]);
        auto near = [&](double x, double y) { V3 q; return look(x, y, q) && clay::len(q - S[i]) < 1.6 * spread(S[i]) ? q : S[i]; };
        V3 q = clay::cross(near(u + h, v) - near(u - h, v), near(u, v + h) - near(u, v - h));
        const double ql = clay::len(q);
        N[i] = ql > 1e-9 ? q * (1. / ql) : look_v;
        if (clay::dot(N[i], look_v) < 0.) N[i] = N[i] * -1.;
        double z = m.v[i].z;
        if (p.slope_hi > 0.) {
            const double a = std::sin(p.slope_lo * M_PI / 180.), b = std::sin(p.slope_hi * M_PI / 180.);
            const double t = std::clamp((clay::dot(N[i], look_v) - a) / (b - a), 0., 1.);
            z *= t * t * (3. - 2. * t);
        }
        z = m.v[i].z = std::max(z, std::min(RIM, height));
        if (p.engrave) { T[i] = S[i] + look_v * p.lift; P[i] = S[i] - look_v * z; continue; }
        V3 B = S[i];
        if (p.smooth_surface > 0.) {
            double s = 0., w = 1.;
            for (int k = 0; k < 12; ++k) {
                const double a = k * M_PI / 6., r = p.smooth_surface * (k % 2 ? 1. : 1.9);
                V3 e;
                if (look(u + r * std::cos(a), v + r * std::sin(a), e) && clay::len(e - S[i]) < 4. * r * spread(S[i]) + 0.06) { s += clay::dot(e - S[i], look_v); w += 1.; }
            }
            const double up = std::max(s / w, std::min(0., p.min_cover - z));
            if (std::abs(up) > 0.01) { B = S[i] + look_v * up; ++log.lifted; }
        }
        const V3 dir = p.straight ? look_v : N[i];
        T[i] = B + dir * z;
        if (p.straight && p.min_thick > 0.) {
            const double want = std::min(p.min_thick, z), have = clay::dot(T[i] - S[i], N[i]);
            if (have < want) { T[i] = T[i] + N[i] * (want - have); ++log.thickened; }
        }
        P[i] = S[i] - dir * p.sink;
    }

    // 6. The two skins and the wall round the edge. Anything not closed goes back to bake().
    clay::Mesh r;
    r.v = T;
    r.v.insert(r.v.end(), P.begin(), P.end());
    const int ni = int(n);
    std::unordered_map<uint64_t, int> ec;
    for (const clay::Tri &t : m.f) for (int k = 0; k < 3; ++k) ++ec[clay::ekey(t[k], t[(k + 1) % 3])];
    for (const clay::Tri &t : m.f) { r.f.push_back(t); r.f.push_back({ t[2] + ni, t[1] + ni, t[0] + ni }); }
    for (const clay::Tri &t : m.f)
        for (int k = 0; k < 3; ++k) {
            const int a = t[k], b = t[(k + 1) % 3], c = ec[clay::ekey(a, b)];
            if (c > 2) return {};
            if (c == 1) { r.f.push_back({ b, a, a + ni }); r.f.push_back({ b, a + ni, b + ni }); ++log.boundary_edges; }
        }
    std::unordered_map<uint64_t, int> de;
    auto dk = [](int a, int b) { return (uint64_t(uint32_t(a)) << 32) | uint32_t(b); };
    for (const clay::Tri &t : r.f) for (int k = 0; k < 3; ++k) ++de[dk(t[k], t[(k + 1) % 3])];
    for (const auto &kv : de) { auto it = de.find(dk(int(kv.first & 0xffffffff), int(kv.first >> 32))); if (it == de.end() || it->second != kv.second) return {}; }
    double vol = 0.;
    for (const clay::Tri &t : r.f) vol += clay::dot(r.v[t[0]], clay::cross(r.v[t[1]], r.v[t[2]]));
    if (vol <= 0.) return {};
    log.volume_mm3 = vol / 6.;
    log.part_verts = long(r.v.size());
    log.part_tris  = long(r.f.size());
    log.footprint_tris_raw = long(m.f.size());
    for (const V3 &q : m.v) log.h_max = std::max(log.h_max, q.z);
    return r;
}

} // namespace Slic3r
