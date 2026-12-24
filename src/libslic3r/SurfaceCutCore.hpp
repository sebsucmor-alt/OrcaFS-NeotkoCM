// Surface Cut (22-dic-2026): partir un sólido en piezas por curvas cerradas dibujadas sobre su superficie, SIN booleanas.
//
//   1. la curva se mete en la malla: solo se parten los triángulos por los que pasa (partir cara y partir arista, dos
//      operaciones que nunca abren la malla), y queda como una cadena de aristas;
//   2. se inunda a cada lado sin cruzar la curva: cada zona es una pieza;
//   3. la tapa (membrana) se apoya en los MISMOS vértices de la curva y la comparten las dos piezas, una vuelta del revés.
//      Es un campo de alturas sobre una dirección: no puede doblarse, y las piezas salen por esa dirección;
//   4. los conectores nacen de la propia tapa (el pivote en una pieza, su hueco con holgura en la otra).
//
// 24-dic-2026: la tapa puede ser una BASE PLANA hundida en la pieza (paredes inclinadas desde la curva hasta un suelo
// plano) para que lo cortado se imprima tumbado sobre ella; el motor busca solo la mejor (`busca`). Sigue siendo un campo de
// alturas sobre una dirección. Y hay enganches de CLIC (`Clip`): sueltos, de dos puntas, o de una sola punta en una pieza.
//
// C++17 estándar, sin librerías: pensado para copiarlo al fork de Orca tal cual. Unidades: mm.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <limits>
#include <map>
#include <queue>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace corte {

constexpr double PI_ = 3.14159265358979323846;   // M_PI no está en MSVC sin su macro
struct V3 { double x = 0, y = 0, z = 0; };
inline V3 operator+(const V3 &a, const V3 &b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
inline V3 operator-(const V3 &a, const V3 &b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
inline V3 operator*(const V3 &a, double k) { return { a.x * k, a.y * k, a.z * k }; }
inline double dot(const V3 &a, const V3 &b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3 cross(const V3 &a, const V3 &b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
inline double len(const V3 &a) { return std::sqrt(dot(a, a)); }
inline V3 unit(const V3 &a) { const double l = len(a); return l > 1e-300 ? a * (1 / l) : V3{ 0, 0, 1 }; }

using Tri = std::array<int, 3>;
struct Malla { std::vector<V3> v; std::vector<Tri> f; };

// ───────── árbol de cajas ─────────
struct Arbol {
    struct N { V3 a, b; int izq = -1, der = -1, ini = 0, fin = 0; };
    const std::vector<V3> *v = nullptr; const std::vector<Tri> *f = nullptr;
    std::vector<N> n; std::vector<int> id;
    void haz(const std::vector<V3> &V, const std::vector<Tri> &F) {
        v = &V; f = &F; n.clear(); id.resize(F.size());
        std::vector<V3> c(F.size());
        for (size_t i = 0; i < F.size(); ++i) { id[i] = int(i); c[i] = (V[F[i][0]] + V[F[i][1]] + V[F[i][2]]) * (1. / 3); }
        if (!F.empty()) { n.reserve(F.size() / 2 + 4); hazN(0, int(F.size()), c); }
    }
    int hazN(int a, int b, std::vector<V3> &c) {
        const int yo = int(n.size()); n.emplace_back();
        V3 lo{ 1e300, 1e300, 1e300 }, hi{ -1e300, -1e300, -1e300 }, cl = lo, ch = hi;
        for (int i = a; i < b; ++i) {
            for (int k : (*f)[id[i]]) { const V3 &p = (*v)[k]; lo = { std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z) }; hi = { std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z) }; }
            const V3 &q = c[id[i]]; cl = { std::min(cl.x, q.x), std::min(cl.y, q.y), std::min(cl.z, q.z) }; ch = { std::max(ch.x, q.x), std::max(ch.y, q.y), std::max(ch.z, q.z) };
        }
        n[yo].a = lo; n[yo].b = hi; n[yo].ini = a; n[yo].fin = b;
        if (b - a <= 6) return yo;
        const V3 e = ch - cl; const int eje = e.x >= e.y && e.x >= e.z ? 0 : e.y >= e.z ? 1 : 2;
        auto k = [&](int i) { return eje == 0 ? c[i].x : eje == 1 ? c[i].y : c[i].z; };
        const int m = (a + b) / 2;
        std::nth_element(id.begin() + a, id.begin() + m, id.begin() + b, [&](int i, int j) { return k(i) < k(j); });
        const int l = hazN(a, m, c); const int r = hazN(m, b, c);
        n[yo].izq = l; n[yo].der = r; return yo;
    }
    static double d2caja(const N &c, const V3 &p) {
        const double x = std::max({ c.a.x - p.x, 0., p.x - c.b.x }), y = std::max({ c.a.y - p.y, 0., p.y - c.b.y }), z = std::max({ c.a.z - p.z, 0., p.z - c.b.z });
        return x * x + y * y + z * z;
    }
    static V3 enTri(const V3 &p, const V3 &a, const V3 &b, const V3 &c) {   // Ericson, el punto más cercano del triángulo
        const V3 ab = b - a, ac = c - a, ap = p - a; const double d1 = dot(ab, ap), d2 = dot(ac, ap);
        if (d1 <= 0 && d2 <= 0) return a;
        const V3 bp = p - b; const double d3 = dot(ab, bp), d4 = dot(ac, bp);
        if (d3 >= 0 && d4 <= d3) return b;
        const double vc = d1 * d4 - d3 * d2; if (vc <= 0 && d1 >= 0 && d3 <= 0) return a + ab * (d1 / (d1 - d3));
        const V3 cp = p - c; const double d5 = dot(ab, cp), d6 = dot(ac, cp);
        if (d6 >= 0 && d5 <= d6) return c;
        const double vb = d5 * d2 - d1 * d6; if (vb <= 0 && d2 >= 0 && d6 <= 0) return a + ac * (d2 / (d2 - d6));
        const double va = d3 * d6 - d5 * d4; if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0) return b + (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6)));
        const double s = va + vb + vc; if (std::abs(s) < 1e-300) return a;
        return a + ab * (vb / s) + ac * (vc / s);
    }
    /// La cara más cercana a p (-1 si no hay). `vale` filtra caras.
    int cerca(const V3 &p, V3 &q, double &d2, const std::function<bool(int)> &vale = {}) const {
        int mejor = -1; d2 = 1e300; if (n.empty()) return -1;
        std::vector<int> st{ 0 };
        while (!st.empty()) {
            const N &c = n[st.back()]; st.pop_back();
            if (d2caja(c, p) >= d2) continue;
            if (c.izq < 0) { for (int i = c.ini; i < c.fin; ++i) { if (vale && !vale(id[i])) continue; const Tri &t = (*f)[id[i]]; const V3 r = enTri(p, (*v)[t[0]], (*v)[t[1]], (*v)[t[2]]); const double d = dot(r - p, r - p); if (d < d2) { d2 = d; q = r; mejor = id[i]; } } }
            else { const bool iz = d2caja(n[c.izq], p) < d2caja(n[c.der], p); st.push_back(iz ? c.der : c.izq); st.push_back(iz ? c.izq : c.der); }
        }
        return mejor;
    }
    static bool cortaTri(const V3 &o, const V3 &d, const V3 &a, const V3 &b, const V3 &c, double &t) {
        const V3 e1 = b - a, e2 = c - a, h = cross(d, e2); const double det = dot(e1, h);
        if (std::abs(det) < 1e-14 * len(e1) * len(e2) * len(d)) return false;
        const V3 s = o - a; const double u = dot(s, h) / det; if (u < 0 || u > 1) return false;
        const V3 q = cross(s, e1); const double w = dot(d, q) / det; if (w < 0 || u + w > 1) return false;
        t = dot(e2, q) / det; return true;
    }
    /// Todas las caras que cruza o + d·t, t en [t0, t1]: llama a `fn(cara, t)`; si devuelve false, para.
    void rayo(const V3 &o, const V3 &d, double t0, double t1, const std::function<bool(int, double)> &fn) const {
        if (n.empty()) return;
        const V3 inv{ 1 / (std::abs(d.x) > 1e-300 ? d.x : 1e-300), 1 / (std::abs(d.y) > 1e-300 ? d.y : 1e-300), 1 / (std::abs(d.z) > 1e-300 ? d.z : 1e-300) };
        std::vector<int> st{ 0 };
        while (!st.empty()) {
            const N &c = n[st.back()]; st.pop_back();
            double a = t0, b = t1;
            auto eje = [&](double lo, double hi, double p, double i) { double u = (lo - p) * i, w = (hi - p) * i; if (u > w) std::swap(u, w); a = std::max(a, u - 1e-12 * std::abs(u)); b = std::min(b, w + 1e-12 * std::abs(w)); };
            eje(c.a.x, c.b.x, o.x, inv.x); eje(c.a.y, c.b.y, o.y, inv.y); eje(c.a.z, c.b.z, o.z, inv.z);
            if (a > b) continue;
            if (c.izq < 0) { for (int i = c.ini; i < c.fin; ++i) { const Tri &t = (*f)[id[i]]; double w; if (cortaTri(o, d, (*v)[t[0]], (*v)[t[1]], (*v)[t[2]], w) && w >= t0 && w <= t1) if (!fn(id[i], w)) return; } }
            else { st.push_back(c.izq); st.push_back(c.der); }
        }
    }
    /// Dentro del sólido: suma con signo de los cruces, por mayoría de tres direcciones torcidas.
    bool dentro(const V3 &p, const std::function<bool(int)> &vale = {}) const {
        static const V3 D[3] = { unit({ 0.3137, 0.5411, 0.7803 }), unit({ -0.7219, 0.2953, 0.6257 }), unit({ 0.4513, -0.8127, 0.3691 }) };
        int si = 0;
        for (const V3 &d : D) {
            int w = 0;
            rayo(p, d, 0, 1e9, [&](int i, double) { if (vale && !vale(i)) return true; const Tri &t = (*f)[i]; w += dot(cross((*v)[t[1]] - (*v)[t[0]], (*v)[t[2]] - (*v)[t[0]]), d) > 0 ? 1 : -1; return true; });
            si += w > 0;
        }
        return si >= 2;
    }
};

// ───────── malla con vecinos ─────────
// Media arista h = 3·cara + k: va de tri[h] a tri[sig(h)]. gem[h] = su gemela en la cara vecina, -1 = borde.
struct Red {
    std::vector<V3> v; std::vector<int> tri, gem, orig, sale;   // orig: la cara de partida; sale: una media arista que nace en cada vértice
    static int sig(int h) { return h % 3 == 2 ? h - 2 : h + 1; }
    static int ant(int h) { return h % 3 == 0 ? h + 2 : h - 1; }
    int caras() const { return int(tri.size() / 3); }
    void haz(const std::vector<V3> &V, const std::vector<Tri> &F) {
        v = V; tri.resize(F.size() * 3); gem.assign(F.size() * 3, -1); orig.resize(F.size()); sale.assign(V.size(), -1);
        for (size_t i = 0; i < F.size(); ++i) { orig[i] = int(i); for (int k = 0; k < 3; ++k) { tri[3 * i + k] = F[i][k]; sale[F[i][k]] = int(3 * i + k); } }
        // Gemelas ordenando las aristas; si más de dos caras comparten una, se emparejan de dos en dos las de sentido contrario.
        std::vector<std::pair<uint64_t, int>> e(tri.size());
        for (int h = 0; h < int(tri.size()); ++h) { const uint32_t a = tri[h], b = tri[sig(h)]; e[h] = { (uint64_t(std::min(a, b)) << 32) | std::max(a, b), h }; }
        std::sort(e.begin(), e.end());
        for (size_t i = 0; i < e.size();) {
            size_t j = i; while (j < e.size() && e[j].first == e[i].first) ++j;
            for (size_t p = i; p < j; ++p) if (gem[e[p].second] < 0)
                for (size_t q = p + 1; q < j; ++q) if (gem[e[q].second] < 0 && tri[e[p].second] != tri[e[q].second]) { gem[e[p].second] = e[q].second; gem[e[q].second] = e[p].second; break; }
            i = j;
        }
    }
    void une(int a, int b) { if (a >= 0) gem[a] = b; if (b >= 0) gem[b] = a; }
    void pon(int f, int a, int b, int c) { tri[3 * f] = a; tri[3 * f + 1] = b; tri[3 * f + 2] = c; sale[a] = 3 * f; sale[b] = 3 * f + 1; sale[c] = 3 * f + 2; }
    int nueva(int de) { const int f = caras(); tri.resize(tri.size() + 3); gem.resize(gem.size() + 3, -1); orig.push_back(orig[de]); return f; }
    int vert(const V3 &p) { v.push_back(p); sale.push_back(-1); return int(v.size()) - 1; }
    int parteCara(int f, const V3 &p) {
        const int a = tri[3 * f], b = tri[3 * f + 1], c = tri[3 * f + 2], ga = gem[3 * f], gb = gem[3 * f + 1], gc = gem[3 * f + 2];
        const int m = vert(p), g = nueva(f), h = nueva(f);
        pon(f, a, b, m); pon(g, b, c, m); pon(h, c, a, m);
        une(3 * f, ga); une(3 * g, gb); une(3 * h, gc);
        une(3 * f + 1, 3 * g + 2); une(3 * g + 1, 3 * h + 2); une(3 * h + 1, 3 * f + 2);
        return m;
    }
    int parteArista(int h, const V3 &p) {
        const int g = gem[h], f = h / 3, u = tri[h], w = tri[sig(h)], x = tri[ant(h)], gs = gem[sig(h)], ga = gem[ant(h)];
        const int m = vert(p), f2 = nueva(f);
        pon(f, u, m, x); pon(f2, m, w, x);
        une(3 * f + 2, ga); une(3 * f2 + 1, gs); une(3 * f + 1, 3 * f2 + 2);
        gem[3 * f] = gem[3 * f2] = -1;
        if (g >= 0) {
            const int q = g / 3, y = tri[ant(g)], hs = gem[sig(g)], ha = gem[ant(g)], q2 = nueva(q);   // g: w → u
            pon(q, w, m, y); pon(q2, m, u, y);
            une(3 * q + 2, ha); une(3 * q2 + 1, hs); une(3 * q + 1, 3 * q2 + 2);
            une(3 * f2, 3 * q); une(3 * f, 3 * q2);
        }
        return m;
    }
    /// Gira la arista h (dentro de una misma cara de partida).
    void gira(int h) {
        const int g = gem[h], f = h / 3, q = g / 3, a = tri[h], b = tri[sig(h)], c = tri[ant(h)], d = tri[ant(g)];
        const int bc = gem[sig(h)], ca = gem[ant(h)], ad = gem[sig(g)], db = gem[ant(g)];
        pon(f, c, a, d); pon(q, d, b, c);
        une(3 * f, ca); une(3 * f + 1, ad); une(3 * q, db); une(3 * q + 1, bc); une(3 * f + 2, 3 * q + 2);
    }
    /// Medias aristas que nacen en el vértice a.
    void abanico(int a, std::vector<int> &out) const {
        out.clear(); const int s = sale[a]; if (s < 0) return;
        int h = s; do { out.push_back(h); h = gem[ant(h)]; } while (h >= 0 && h != s && out.size() < 4096);
        if (h == s) return;
        for (h = gem[s]; h >= 0 && out.size() < 4096;) { h = sig(h); if (h == s) break; out.push_back(h); h = gem[h]; }
    }
    int arista(int a, int b, std::vector<int> &tmp) const { abanico(a, tmp); for (int h : tmp) if (tri[sig(h)] == b) return h; return -1; }
    V3 normal(int f) const { return cross(v[tri[3 * f + 1]] - v[tri[3 * f]], v[tri[3 * f + 2]] - v[tri[3 * f]]); }
};
inline uint64_t clave(int a, int b) { if (a > b) std::swap(a, b); return (uint64_t(uint32_t(a)) << 32) | uint32_t(b); }

/// Giros de Delaunay en las caras tocadas. Solo entre caras de la misma cara de partida (son planas entre sí) y nunca una arista fija.
inline void ordena(Red &r, std::vector<int> cola, const std::unordered_set<uint64_t> &fijas, bool plano) {
    size_t giros = 0; const size_t tope = 60 * cola.size() + 5000;
    while (!cola.empty() && giros < tope) {
        const int h = cola.back(); cola.pop_back(); const int g = r.gem[h];
        if (g < 0 || r.orig[h / 3] != r.orig[g / 3]) continue;
        const int a = r.tri[h], b = r.tri[Red::sig(h)], c = r.tri[Red::ant(h)], d = r.tri[Red::ant(g)];
        if (c == d || (!fijas.empty() && fijas.count(clave(a, b)))) continue;
        const V3 &A = r.v[a], &B = r.v[b], &C = r.v[c], &D = r.v[d];
        const double sc = len(cross(A - C, B - C)), cc = dot(A - C, B - C), sd = len(cross(A - D, B - D)), cd = dot(A - D, B - D);
        if (sc * cd + cc * sd >= -1e-9 * (std::abs(sc * cd) + std::abs(cc * sd) + 1e-300)) continue;     // ángulos opuestos ≤ 180°
        const V3 N = plano ? V3{ 0, 0, 1 } : unit(r.normal(h / 3) + r.normal(g / 3));
        const double L = dot(C - D, C - D);
        if (dot(cross(A - C, D - C), N) <= 1e-9 * L || dot(cross(D - C, B - C), N) <= 1e-9 * L) continue;  // no convexo
        r.gira(h); ++giros;
        const int f = h / 3, q = g / 3;
        for (int k = 0; k < 2; ++k) { cola.push_back(3 * f + k); cola.push_back(3 * q + k); }
    }
}

/// Hace que la arista a-b exista en una malla plana (girando las que la cruzan, como Sloan). Sin sitio para ella, no hace nada.
inline bool recupera(Red &r, int a, int b) {
    std::vector<int> ab; if (r.arista(a, b, ab) >= 0 || r.arista(b, a, ab) >= 0) return true;
    auto ar = [&](int x, int y, int z) { const V3 &p = r.v[x], &q = r.v[y], &w = r.v[z]; return (q.x - p.x) * (w.y - p.y) - (q.y - p.y) * (w.x - p.x); };
    std::vector<std::pair<int, int>> cola; int h = -1; r.abanico(a, ab);
    for (int g : ab) { const int e = Red::sig(g), p = r.tri[e], q = r.tri[Red::sig(e)]; if (ar(a, b, p) < 0 && ar(a, b, q) > 0 && ar(p, q, b) < 0) { h = e; break; } }
    for (int paso = 0; paso < 200; ++paso) {   // todas las que cruza
        if (h < 0 || r.gem[h] < 0) return false; cola.push_back({ r.tri[h], r.tri[Red::sig(h)] }); const int g = r.gem[h], z = r.tri[Red::ant(g)]; if (z == b) break; const double k = ar(a, b, z); if (k == 0) return false; h = k > 0 ? Red::sig(g) : Red::ant(g);
    }
    for (size_t i = 0; i < cola.size(); ++i) {
        if (i > 2000) return false; const auto e = cola[i]; int g = r.arista(e.first, e.second, ab); if (g < 0) { g = r.arista(e.second, e.first, ab); if (g < 0) continue; } if (r.gem[g] < 0) return false;
        const int p = r.tri[g], q = r.tri[Red::sig(g)], x = r.tri[Red::ant(g)], y = r.tri[Red::ant(r.gem[g])];
        if (ar(y, q, x) <= 1e-12 || ar(x, p, y) <= 1e-12) { cola.push_back(e); continue; }   // no convexo: luego
        r.gira(g); if (x != a && x != b && y != a && y != b && (ar(a, b, x) > 0) != (ar(a, b, y) > 0)) cola.push_back({ x, y });
    }
    return r.arista(a, b, ab) >= 0 || r.arista(b, a, ab) >= 0;
}

// ───────── polígonos en el plano ─────────
struct P2 { double x = 0, y = 0; };
inline double area2(const P2 &a, const P2 &b, const P2 &c) { return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x); }
inline double areaPol(const std::vector<P2> &p) { double s = 0; for (size_t i = 0, j = p.size() - 1; i < p.size(); j = i++) s += p[j].x * p[i].y - p[i].x * p[j].y; return s / 2; }
inline bool dentroPol(const std::vector<P2> &p, const P2 &q) {
    bool in = false;
    for (size_t i = 0, j = p.size() - 1; i < p.size(); j = i++) if ((p[i].y > q.y) != (p[j].y > q.y) && q.x < (p[j].x - p[i].x) * (q.y - p[i].y) / (p[j].y - p[i].y) + p[i].x) in = !in;
    return in;
}
inline double distSeg(const P2 &q, const P2 &a, const P2 &b) {
    const double dx = b.x - a.x, dy = b.y - a.y, l = dx * dx + dy * dy, t = l > 0 ? std::clamp(((q.x - a.x) * dx + (q.y - a.y) * dy) / l, 0., 1.) : 0;
    return std::hypot(q.x - a.x - t * dx, q.y - a.y - t * dy);
}
inline double distPol(const std::vector<P2> &p, const P2 &q) { double d = 1e300; for (size_t i = 0, j = p.size() - 1; i < p.size(); j = i++) d = std::min(d, distSeg(q, p[j], p[i])); return d; }
/// Cruces entre lados no vecinos (para en `tope`).
inline int cruces(const std::vector<P2> &p, int tope = 1) {
    const int n = int(p.size()); int c = 0;
    // Barrido por x para no mirar todos con todos.
    std::vector<int> o(n); std::vector<double> lo(n), hi(n);
    for (int i = 0; i < n; ++i) { const P2 &a = p[i], &b = p[(i + 1) % n]; o[i] = i; lo[i] = std::min(a.x, b.x); hi[i] = std::max(a.x, b.x); }
    std::sort(o.begin(), o.end(), [&](int i, int j) { return lo[i] < lo[j]; });
    for (int s = 0; s < n; ++s) for (int t = s + 1; t < n && lo[o[t]] <= hi[o[s]]; ++t) {
        const int i = o[s], j = o[t]; if (j == (i + 1) % n || i == (j + 1) % n) continue;
        const P2 &a = p[i], &b = p[(i + 1) % n], &e = p[j], &f = p[(j + 1) % n];
        if (std::max(a.y, b.y) < std::min(e.y, f.y) || std::max(e.y, f.y) < std::min(a.y, b.y)) continue;
        const double u = area2(a, b, e), w = area2(a, b, f), y = area2(e, f, a), z = area2(e, f, b);
        if (((u >= 0) != (w >= 0)) && ((y >= 0) != (z >= 0))) if (++c >= tope) return c;
    }
    return c;
}
/// Recorte de orejas que conserva TODOS los puntos (también los alineados). `P` puede llevar agujeros (horarios), unidos por puentes.
inline bool orejas1(const std::vector<P2> &pts, std::vector<int> ext, std::vector<std::vector<int>> huecos, std::vector<Tri> &out, double margen) {
    auto P = [&](int i) -> const P2 & { return pts[i]; };
    std::sort(huecos.begin(), huecos.end(), [&](const std::vector<int> &a, const std::vector<int> &b) {
        auto mx = [&](const std::vector<int> &h) { double m = -1e300; for (int i : h) m = std::max(m, P(i).x); return m; }; return mx(a) > mx(b); });
    for (size_t hi = 0; hi < huecos.size(); ++hi) {
        const auto &h = huecos[hi];
        // El puente más corto que no cruza nada (ni este anillo ni los huecos que quedan).
        std::vector<std::array<double, 3>> cand;
        for (size_t i = 0; i < h.size(); ++i) for (size_t j = 0; j < ext.size(); ++j) cand.push_back({ std::hypot(P(h[i]).x - P(ext[j]).x, P(h[i]).y - P(ext[j]).y), double(i), double(j) });
        std::sort(cand.begin(), cand.end());
        bool ok = false;
        for (const auto &c : cand) {
            const size_t i = size_t(c[1]), j = size_t(c[2]); const P2 a = P(h[i]), b = P(ext[j]);
            auto choca = [&](const std::vector<int> &r) {
                for (size_t k = 0; k < r.size(); ++k) {
                    const int u = r[k], w = r[(k + 1) % r.size()]; if (u == h[i] || w == h[i] || u == ext[j] || w == ext[j]) continue;
                    if ((area2(a, b, P(u)) >= 0) != (area2(a, b, P(w)) >= 0) && (area2(P(u), P(w), a) >= 0) != (area2(P(u), P(w), b) >= 0)) return true;
                } return false; };
            if (choca(ext)) continue;
            bool mal = false; for (size_t k = hi; k < huecos.size() && !mal; ++k) mal = choca(huecos[k]);
            if (mal) continue;
            // el puente tiene que salir hacia dentro en ese punto del anillo (importa si el punto está repetido por otro puente)
            const P2 pa = P(ext[(j + ext.size() - 1) % ext.size()]), pn = P(ext[(j + 1) % ext.size()]);
            const bool conv = area2(pa, b, pn) > 0, iz1 = area2(pa, b, a) > 0, iz2 = area2(b, pn, a) > 0;
            if (conv ? !(iz1 && iz2) : !(iz1 || iz2)) continue;
            std::vector<int> r(ext.begin(), ext.begin() + j + 1);
            for (size_t k = 0; k <= h.size(); ++k) r.push_back(h[(i + k) % h.size()]);
            r.insert(r.end(), ext.begin() + j, ext.end()); ext = std::move(r); ok = true; break;
        }
        if (!ok) return false;
    }
    std::vector<int> L = ext; const size_t total = L.size();
    size_t i = 0, sin = 0;
    double tol = 0;
    { P2 lo{ 1e300, 1e300 }, hi{ -1e300, -1e300 }; for (int k : L) { lo.x = std::min(lo.x, P(k).x); lo.y = std::min(lo.y, P(k).y); hi.x = std::max(hi.x, P(k).x); hi.y = std::max(hi.y, P(k).y); } tol = (margen > 0 ? margen : 1e-13) * ((hi.x - lo.x) * (hi.x - lo.x) + (hi.y - lo.y) * (hi.y - lo.y)); }
    while (L.size() > 3) {
        const size_t n = L.size(); i %= n;
        const int a = L[(i + n - 1) % n], b = L[i], c = L[(i + 1) % n];
        const double s = area2(P(a), P(b), P(c));
        bool ok = margen > 0 ? s > -tol : s > tol; const double e = margen > 0 ? tol : 0;
        if (ok) for (size_t k = 0; k < n && ok; ++k) {
            const int q = L[k]; if (q == a || q == b || q == c) continue;
            const P2 &p = P(q);
            if (margen > 0 ? (area2(P(a), P(b), p) > e && area2(P(b), P(c), p) > e && area2(P(c), P(a), p) > e) : (area2(P(a), P(b), p) >= 0 && area2(P(b), P(c), p) >= 0 && area2(P(c), P(a), p) >= 0)) ok = false;
        }
        if (ok) { out.push_back({ a, b, c }); L.erase(L.begin() + i); sin = 0; i = i ? i - 1 : 0; if (n % 2) ++i; }
        else { ++i; if (++sin > n + 1) return false; }
    }
    if (area2(P(L[0]), P(L[1]), P(L[2])) <= (margen > 0 ? -tol : 0)) return false;
    out.push_back({ L[0], L[1], L[2] });
    return out.size() == total - 2;
}
/// Exacto primero; si los puntos están tan alineados que no hay oreja limpia, con un margen de milésimas de micra².
inline bool orejas(const std::vector<P2> &pts, const std::vector<int> &ext, const std::vector<std::vector<int>> &huecos, std::vector<Tri> &out) {
    for (double m : { 0., 1e-12, 1e-10, 1e-8 }) { out.clear(); if (orejas1(pts, ext, huecos, out, m)) return true; }
    return false;
}

// ───────── datos ─────────
struct Conector {
    int    lazo = 0;
    P2     uv;                  // sitio en la tapa, en su plano (mm)
    bool   automatico = true;   // el sitio lo elige el motor (donde más carne hay)
    int    lados = 24;          // 3, 4, 6 o 24 (redondo)
    double radio = 3, alto = 4, holgura = 0.15, giro = 0, punta = 0.6;   // punta: chaflán arriba
    bool   puesto = false;      // puesto a mano en `sitio` (3D): se lleva a la tapa por su dirección
    V3     sitio;
    int    tipo = 0;            // 0 = pivote en la pieza que se queda (la del suelo o la grande), 1 = en la otra, 2 = suelto (hueco en las dos)
    int    cuantos = 1;         // automáticos: cuántos (0 = los que pida el tamaño de la tapa)
    // Clic: dos brazos que se doblan hacia dentro, con un gancho cada uno. Rectangular; `radio` es medio ancho.
    bool   clic = false;
    bool   fijo = false;        // el gancho no tiene rampa de vuelta: no sale
    int    fuerza = 1;          // 0 suave, 1 media, 2 fuerte
    double grueso = 0;          // la otra medida del clip (0 = la mitad del ancho)
    double arriba = -1;         // hacia dónde está el cielo en el plano de la tapa (radianes; -1 = la pieza que se queda no imprime el hueco de lado). Lo pone el motor
    double junta = 0;           // lo que separan las tapas (lo pone el motor): el clip suelto lo salva
    double ajuste = 1;          // cuánto se encogió para caber (lo pone el motor)
    // Imán redondo pegado en cada pieza (tipo 2): `radio` y `alto` son los del imán, `holgura` por lado.
    bool   iman = false;
    bool   guia = true;         // si en el corte solo cabe un imán, un pivote al lado para que la pieza no gire
    bool   marca = false;       // lo pone el motor: el punto grabado que dice en qué pieza va la marca del imán hacia fuera
};
/// El hueco de un imán: (radio, hondo) desde la cara. Boca con chaflán de 0,3, pared recta 0,1 más honda que el imán y techo a 45°:
/// el imán topa en el arranque del cono, unas décimas por debajo de la cara, así que nunca impide que las piezas cierren.
inline std::vector<P2> huecoIman(const Conector &k) { const double r = k.radio + k.holgura, h = k.alto + 0.1, b = std::min(0.3, 0.3 * k.alto); return { { r + b, 0 }, { r, b }, { r, h }, { 0.4, h + r - 0.4 } }; }
/// Los imanes que se venden, de mayor a menor: si el pedido no cabe, el siguiente que exista (uno de 4,7 mm no sirve de nada).
inline std::vector<P2> tallasIman(double d, double h) {
    std::vector<P2> t{ { d, h } }; for (const P2 &q : { P2{ 12, 3 }, P2{ 10, 3 }, P2{ 10, 2 }, P2{ 8, 3 }, P2{ 8, 2 }, P2{ 6, 3 }, P2{ 6, 2 }, P2{ 5, 2 }, P2{ 5, 1 }, P2{ 4, 2 }, P2{ 4, 1 }, P2{ 3, 2 }, P2{ 3, 1 } }) if (q.x <= d + 1e-9 && q.y <= h + 1e-9 && (q.x < d - 1e-9 || q.y < h - 1e-9)) t.push_back(q);
    return t;
}
/// abomba: mm que la tapa se mete en la pieza grande (negativo: en la pequeña), se dibuje la curva como se dibuje.
struct Lazo {
    std::vector<V3> pts; double abomba = 0; double holgura = 0;
    int    forma = 0;           // 0 = tensa (con abomba), 1 = base plana a mano, 2 = base plana automática
    double hondo = 5;           // base plana: mm de la base por debajo del punto más hundido de la curva
    double pared = 45;          // base plana: grados de la pared con la base (90 = recta)
    double sube = 0, lado = 0;  // base plana: grados que se inclina la salida, hacia arriba y hacia un lado
};   // abomba: mm que la tapa se mete en la pieza grande (negativo: en la pequeña), se dibuje la curva como se dibuje
struct Opciones { double holgura = 0; double malla = 0; double pared = 1.0; };   // holgura entre tapas, para las curvas que no traen la suya (el borde se queda en su sitio)

/// Medidas de un clip. Un extremo, desde la junta (z = 0) hasta la punta (z = L); x es la dirección en la que se doblan los
/// brazos. Todo sale de ancho, largo, holgura y fuerza; `flexion` es lo que se estira la raíz del brazo al entrar, en %.
/// El brazo es lo más grueso que deja esa flexión, sin pasar de unos 2,5 / 5 / 10 N para doblarlo (PLA, 2300 MPa).
/// La cuenta es la de la guía de Bayer para un brazo de grosor constante: e = 1,5 · grosor · flecha / largo².
/// Límites (fichas de Prusament: cede al 2,9 % el PLA y al 5,1 % el PETG; Bayer: 70 % de eso una vez, el 60 % de ahí si se
/// quita y se pone): PLA 2,0 y 1,2; PETG 3,5 y 2,1. Con las capas cruzadas al brazo, la mitad.
struct Clip {
    double hx, hy, c, e, t, zb, f, zl, r, L, in, flexion, j;   // medio ancho, medio grueso, holgura, enganche, brazo, alma, refuerzo, cuello, rampa, largo, punta
    static constexpr double Boca = 0.4, Llano = 0.4;
    explicit Clip(const Conector &k) {
        const double es[3] = { 0.35, 0.45, 0.55 }, fl[3] = { 1.0, 1.35, 1.8 }, em[3] = { 2.5, 5, 10 }; const int q = std::clamp(k.fuerza, 0, 2);
        hx = k.radio; c = k.holgura; j = k.junta; L = k.alto + j; e = std::min(es[q], 0.3 + 0.03 * std::max(0., hx - 1.5));
        hy = (k.grueso > 0 ? k.grueso * k.ajuste : std::clamp(k.radio, 3., 7.)) / 2; zb = k.tipo == 2 ? 0.8 + j : 0.6;
        const double H = c + e; r = k.fijo ? 0 : H;                                     // 45° de vuelta si se quita, 90° si no
        double tt = 0.8; for (int v = 0; v < 3; ++v) {                                 // brazo, punta y largo dependen unos de otros
            in = std::clamp(tt - 0.5, 0.2, 0.5); zl = std::max(zb + 1., L - (H + in) / std::tan(PI_ / 6) - Llano - r);
            const double b = zl + r + Llano / 2 - zb; tt = std::clamp(std::min((k.tipo == 2 ? 1. : 0.7) * fl[q] / 100 * b * b / (1.5 * e), b * std::cbrt(2 * em[q] / (hy * 2300 * e))), 0.85, std::max(0.85, hx - e - 0.35)); flexion = 150 * tt * e / (b * b); }
        t = tt; f = std::clamp(0.5 * t, 0., std::max(0., std::min(hx - t - 0.3, 0.8 * (zl - zb))));
    }
    bool cabe() const { return hx - t >= e + 0.2 && zl + r + Llano < L && flexion <= 3.6; }
    double dentro() const { return hx - t - f; }   // medio ancho del fondo de la ranura
    /// Perfil de un extremo, por fuera, desde la junta: (x, z).
    std::vector<P2> fuera() const { const double H = c + e; std::vector<P2> p{ { hx, 0 }, { hx, zl } }; p.push_back({ hx + H, zl + r }); p.push_back({ hx + H, zl + r + Llano }); p.push_back({ hx - in, L }); return p; }
    double techo() const { return std::max(0.1, std::min(hy + c, hx + c + e) - 0.35); }
    /// El hueco: medio ancho y medio grueso a cada altura desde la tapa de su pieza. Boca con chaflán, cuello, escalón, bolsillo y techo
    /// a 45°: tumbada la pieza, el hueco se imprime sin soporte dentro (con el techo plano el laminador lo llenaba de árbol).
    std::vector<std::array<double, 3>> hueco() const {
        const double x = hx + c, y = hy + c, B = x + e + 0.25, zp = r > 0 ? zl + c - 0.1 : zl - 0.1;
        return { { x + Boca, y + Boca, 0 }, { x, y, Boca }, { x, y, zp - j }, { B, y, (r > 0 ? zp + e + 0.25 : zp) - j }, { B, y, L + 0.5 - j }, { B - techo(), y - techo(), L + 0.5 - j + techo() } };
    }
};

struct Aviso { std::string que; int lazo = -1; std::vector<V3> donde; bool grave = false; };
struct Tapa {
    std::vector<int> anillo;     // vértices de la malla con la curva dentro, en orden
    V3 c, u, w, n;               // plano de la tapa: c + u·x + w·y + n·alto
    std::vector<P2> pol;         // la curva en el plano
    std::vector<V3> v; std::vector<Tri> f;   // la membrana, en 3D; los primeros anillo.size() vértices son el anillo
    std::vector<P2> q;           // sus vértices en el plano
    std::vector<int> fijos;      // los primeros vértices de v que son de la malla: el anillo y, detrás, los de los huecos
    std::vector<std::vector<int>> huecos;   // anillos de dentro (un vaso: la pared interior), índices en v, horarios
    std::vector<std::pair<int, int>> pares; // sus aristas en la malla, con el lado +n a la izquierda
    std::vector<V3> v0; std::vector<Tri> f0; std::vector<P2> q0;   // la membrana entera, sin huecos: de ella salen las alturas
    int capa = 0;                // la cáscara en la que está la curva
    int izq = -1, der = -1;      // pieza que queda detrás (la tapa mira a +n: su pieza está en -n) y delante
    std::vector<Conector> con;
    double holgura = 0;
    std::vector<int> cruza;      // otras cáscaras por las que pasa (se cortan con ella)
    int  sg = 1;                 // +1: la pieza que se lleva la base (la que se tumba) está en +n; -1: en -n
    bool plana = false;          // base plana; `suelo` = su altura en n, `apoyo` = mm² de esa base
    double suelo = 0, apoyo = 0, hondo = 0, pared = 45, sube = 0, lado = 0;
    bool automatica = false;     // la base la eligió el motor
    double suave = 0;            // base plana: mm junto a la curva en los que la pared empieza tensa (cuando la curva pasa por pliegues)
    std::vector<std::pair<int, int>> pie;   // el pie de la pared: aristas entre puntos de q0
    // Índice en el plano para `altura`: las caras de cada casilla.
    P2 r0; double rk = 0; int rx = 0, ry = 0; std::vector<std::vector<int>> casilla;
    /// Cuánto se retira la tapa de cada pieza por la holgura (en n). Con base plana lo pone todo la otra: la que se tumba apoya entera.
    double retira(bool mas) const { return !plana ? holgura / 2 * (mas ? 1 : -1) : mas == (sg > 0) ? 0 : holgura * (mas ? 1 : -1); }
    std::vector<float> tope[2];   // lo que puede retirarse cada punto sin asomar por la piel, donde la pieza acaba en filo ([1] = la de +n)
    double retira(bool mas, size_t i) const { const double g = retira(mas); return i < tope[mas].size() && std::abs(g) > tope[mas][i] ? (g > 0 ? 1 : -1) * double(tope[mas][i]) : g; }
    void indexa() {
        P2 lo{ 1e300, 1e300 }, hi{ -1e300, -1e300 }; for (auto &p : q0) { lo.x = std::min(lo.x, p.x); lo.y = std::min(lo.y, p.y); hi.x = std::max(hi.x, p.x); hi.y = std::max(hi.y, p.y); }
        const double L = std::max({ hi.x - lo.x, hi.y - lo.y, 1e-6 }); const int k = std::clamp(int(std::sqrt(double(f0.size()))), 4, 128);
        r0 = lo; rk = L / k; rx = int((hi.x - lo.x) / rk) + 1; ry = int((hi.y - lo.y) / rk) + 1; casilla.assign(size_t(rx) * ry, {});
        for (size_t i = 0; i < f0.size(); ++i) { double x0 = 1e300, x1 = -1e300, y0 = 1e300, y1 = -1e300; for (int a : f0[i]) { x0 = std::min(x0, q0[a].x); x1 = std::max(x1, q0[a].x); y0 = std::min(y0, q0[a].y); y1 = std::max(y1, q0[a].y); }
            for (int y = std::max(0, int((y0 - r0.y) / rk)); y <= std::min(ry - 1, int((y1 - r0.y) / rk)); ++y) for (int x = std::max(0, int((x0 - r0.x) / rk)); x <= std::min(rx - 1, int((x1 - r0.x) / rk)); ++x) casilla[size_t(y) * rx + x].push_back(int(i)); }
    }
};
struct Apoyo { double base = 0, voladizo = 0, vuelo = 0; };   // mm² que tocan la cama, mm² que piden soporte, y su volumen (mm³)
struct Pieza { Malla m; std::vector<int> orig; bool tumba = false; V3 abajo; double apoyo = 0; };   // tumba: tiene una base plana de `apoyo` mm² que mira hacia `abajo`   // orig: cara de la malla de entrada, o -1 - cáscara (tapa)
struct Puesto { int lazo = 0; V3 p, n; double radio = 0, alto = 0; bool vale = false; double flexion = 0; };   // cada conector pedido, en su orden: dónde quedó
struct Salida {
    std::vector<Puesto> puestos;
    std::vector<Pieza> piezas; std::vector<Malla> clavijas; std::vector<Tapa> tapas; std::vector<Aviso> avisos;
    bool ok = false; std::string error;
};

// ───────── el corte ─────────
struct Corte {
    Red r; Arbol arbol; Malla base;
    std::vector<int> capa;                      // cáscara suelta de cada cara de partida
    int ncapas = 0;
    std::unordered_set<uint64_t> filo;          // aristas de las curvas
    std::vector<std::vector<int>> camino;
    std::unordered_map<int, std::vector<int>> hijas;
    std::vector<int> tmp;
    int abiertas = 0;

    void prepara(const Malla &m) {
        base = m; r.haz(base.v, base.f); arbol.haz(base.v, base.f);
        capa.assign(base.f.size(), -1); ncapas = 0; abiertas = 0;
        for (int g : r.gem) abiertas += g < 0;
        std::vector<int> st;
        for (int s = 0; s < int(base.f.size()); ++s) if (capa[s] < 0) {
            capa[s] = ncapas; st.push_back(s);
            while (!st.empty()) { const int f = st.back(); st.pop_back(); for (int k = 0; k < 3; ++k) { const int g = r.gem[3 * f + k]; if (g >= 0 && capa[g / 3] < 0) { capa[g / 3] = ncapas; st.push_back(g / 3); } } }
            ++ncapas;
        }
    }
    void apuntaHijas(size_t antes) { for (int f = int(antes); f < r.caras(); ++f) { auto &H = hijas[r.orig[f]]; if (H.empty()) H.push_back(r.orig[f]); H.push_back(f); } }
    int parteA(int h, const V3 &p) {
        const int a = r.tri[h], b = r.tri[Red::sig(h)]; const size_t n = size_t(r.caras());
        const int m = r.parteArista(h, p); apuntaHijas(n);
        if (filo.erase(clave(a, b))) {   // esa arista era de una curva: el punto nuevo también es suyo
            filo.insert(clave(a, m)); filo.insert(clave(m, b));
            for (auto &c : camino) for (size_t i = 0; i + 1 < c.size(); ++i) if ((c[i] == a && c[i + 1] == b) || (c[i] == b && c[i + 1] == a)) { c.insert(c.begin() + i + 1, m); break; }
        }
        return m;
    }
    /// Un punto de la curva pasa a ser vértice de la malla (el que ya hay si cae casi encima).
    int mete(int cara, const V3 &p) {
        auto &H = hijas[cara]; if (H.empty()) H.push_back(cara);
        int mejor = -1; double mm = -1e300; std::array<double, 3> bm{};
        for (int f : H) {
            const V3 &a = r.v[r.tri[3 * f]], &b = r.v[r.tri[3 * f + 1]], &c = r.v[r.tri[3 * f + 2]], n = cross(b - a, c - a); const double A = dot(n, n);
            if (A < 1e-300) continue;
            const std::array<double, 3> w{ dot(cross(b - p, c - p), n) / A, dot(cross(c - p, a - p), n) / A, dot(cross(a - p, b - p), n) / A };
            const double m = std::min({ w[0], w[1], w[2] }); if (m > mm) { mm = m; mejor = f; bm = w; }
        }
        if (mejor < 0) return r.tri[3 * cara];
        const int h0 = 3 * mejor; double corta = 1e300;
        for (int k = 0; k < 3; ++k) corta = std::min(corta, len(r.v[r.tri[h0 + k]] - r.v[r.tri[h0 + (k + 1) % 3]]));
        const double ev = std::min(0.05, 0.15 * corta);
        int vk = -1; double vd = ev;
        for (int k = 0; k < 3; ++k) { const double d = len(r.v[r.tri[h0 + k]] - p); if (d < vd) { vd = d; vk = k; } }
        if (vk >= 0) return r.tri[h0 + vk];
        const double A2 = len(r.normal(mejor));
        for (int k = 0; k < 3; ++k) {   // cerca del lado k→k+1 (el opuesto a k+2)
            const V3 &a = r.v[r.tri[h0 + k]], &b = r.v[r.tri[h0 + (k + 1) % 3]]; const double L = len(b - a), alto = bm[(k + 2) % 3] * A2 / std::max(L, 1e-300);
            if (alto < std::min(0.02, 0.1 * A2 / std::max(L, 1e-300))) { const double t = std::clamp(dot(p - a, b - a) / (L * L), 0.02, 0.98); return parteA(h0 + k, a + (b - a) * t); }
        }
        const size_t n = size_t(r.caras()); const int m = r.parteCara(mejor, p); apuntaHijas(n); return m;
    }
    /// De a a b por la superficie, siguiendo el plano (a, b, normal) y partiendo cada arista que cruza.
    bool anda(int a, int b, const V3 &N, std::vector<int> &c, double lim) {
        const V3 d = r.v[b] - r.v[a], pn = unit(cross(d, N)), o = r.v[a]; const double L = len(d);
        int x = a, previo = -1; const size_t ini = c.size(); std::vector<int> ab;
        for (int paso = 0; paso < 4000; ++paso) {
            r.abanico(x, ab);
            for (int h : ab) if (r.tri[Red::sig(h)] == b || r.tri[Red::ant(h)] == b) { c.push_back(b); return true; }
            int mh = -1; double mt = 0, mp = -1e300;
            const V3 haciaB = unit(r.v[b] - r.v[x]);
            for (int h : ab) {
                const int e = Red::sig(h), p = r.tri[e], q = r.tri[Red::sig(e)];
                const double s = dot(r.v[p] - o, pn), t = dot(r.v[q] - o, pn);
                if ((s > 0) == (t > 0) && s != 0 && t != 0) continue;
                const double k = std::abs(s - t) > 1e-300 ? std::clamp(s / (s - t), 0., 1.) : 0.5;
                const V3 y = r.v[p] + (r.v[q] - r.v[p]) * k; double av = dot(unit(y - r.v[x]), haciaB);
                if (previo >= 0 && (p == previo || q == previo) && len(y - r.v[previo]) < 1e-9) continue;
                if (av > mp) { mp = av; mh = e; mt = k; }
            }
            if (mh < 0 || mp < -0.2) break;
            const int p = r.tri[mh], q = r.tri[Red::sig(mh)]; const double l = len(r.v[q] - r.v[p]), ev = std::min(0.02, 0.08 * l);
            int y; if (mt * l < ev) y = p; else if ((1 - mt) * l < ev) y = q; else y = parteA(mh, r.v[p] + (r.v[q] - r.v[p]) * mt);
            if (y == previo || len(r.v[y] - r.v[a]) > 2 * L + 0.5) break;
            if (std::find(c.begin() + ini, c.end(), y) != c.end()) break;
            c.push_back(y); previo = x; x = y;
        }
        c.resize(ini);
        // No llegó (un pliegue, un borde): el camino más corto por aristas ya hechas.
        std::unordered_map<int, std::pair<double, int>> D; std::priority_queue<std::pair<double, int>, std::vector<std::pair<double, int>>, std::greater<>> Q;
        D[a] = { 0, -1 }; Q.push({ 0, a });
        while (!Q.empty()) {
            auto [dd, y] = Q.top(); Q.pop(); if (dd > D[y].first) continue;
            if (y == b) { std::vector<int> t; for (int z = b; z != a; z = D[z].second) t.push_back(z); c.insert(c.end(), t.rbegin(), t.rend()); return true; }
            r.abanico(y, ab);
            for (int h : ab) for (int z : { r.tri[Red::sig(h)], r.tri[Red::ant(h)] }) { const double nd = dd + len(r.v[z] - r.v[y]); if (nd > lim) continue; auto it = D.find(z); if (it == D.end() || nd < it->second.first - 1e-12) { D[z] = { nd, y }; Q.push({ nd, z }); } }
        }
        return false;
    }
    /// Menos puntos: fuera los que están casi en la recta de sus vecinos (el paseo ya sigue la superficie).
    static std::vector<V3> aligera(const std::vector<V3> &p, double tol, double maxL) {
        std::vector<V3> q; for (const V3 &x : p) if (q.empty() || len(x - q.back()) > 1e-4) q.push_back(x);
        while (q.size() > 1 && len(q.front() - q.back()) < 1e-4) q.pop_back();
        std::vector<V3> s; size_t i = 0; const size_t n = q.size(); if (n < 8) return q;
        while (i < n) {
            s.push_back(q[i]); size_t j = i + 1;
            while (j + 1 <= n) {
                const V3 a = q[i], b = q[(j + 1) % n]; if (len(b - a) > maxL) break;
                bool ok = true; for (size_t k = i + 1; k <= j && k < n && ok; ++k) { const V3 d = b - a; const double L2 = dot(d, d), t = L2 > 0 ? std::clamp(dot(q[k] - a, d) / L2, 0., 1.) : 0; ok = len(q[k] - a - d * t) < tol; }
                if (!ok) break; ++j;
            }
            i = j;
        }
        return s.size() >= 3 ? s : q;
    }
    bool meteLazo(const Lazo &z, std::string &err) {
        double L = 0; for (size_t i = 0; i < z.pts.size(); ++i) L += len(z.pts[(i + 1) % z.pts.size()] - z.pts[i]);
        const std::vector<V3> p = aligera(z.pts, std::max(0.03, L / 40000), std::max(2.0, L / 700));   // hasta 1,4 m de curva, cada 2 mm; más, sería lentísimo
        if (p.size() < 3) { err = "the curve has too few points"; return false; }
        std::vector<int> cara(p.size()); std::vector<V3> pie(p.size());
        std::map<int, int> votos;
        for (size_t i = 0; i < p.size(); ++i) { double d2; cara[i] = arbol.cerca(p[i], pie[i], d2); if (cara[i] < 0) { err = "nothing to cut"; return false; } ++votos[capa[cara[i]]]; }
        // Alguna muestra al aire es normal (una curva suave que dobla una esquina viva); si lo está casi la mitad, es otra pieza u otro sitio.
        { size_t lejos = 0; for (size_t i = 0; i < p.size(); ++i) lejos += len(pie[i] - p[i]) > 1.0; if (5 * lejos > 2 * p.size()) { err = "the curve is not on the part (was the part moved?)"; return false; } }
        // Toda la curva en una sola cáscara: la de la mayoría (dos piezas metidas una en otra se tocan en los bordes).
        int suya = -1, mv = 0; for (auto &kv : votos) if (kv.second > mv) { mv = kv.second; suya = kv.first; }
        for (size_t i = 0; i < p.size(); ++i) if (capa[cara[i]] != suya) {
            double d2; cara[i] = arbol.cerca(p[i], pie[i], d2, [&](int f) { return capa[f] == suya; });
            if (d2 > 0.25) { err = "the curve goes over two separate shells of the part"; return false; }
        }
        std::vector<int> pv(p.size()); std::vector<V3> nv(p.size());
        for (size_t i = 0; i < p.size(); ++i) { pv[i] = mete(cara[i], pie[i]); const Tri &t = base.f[cara[i]]; nv[i] = unit(cross(base.v[t[1]] - base.v[t[0]], base.v[t[2]] - base.v[t[0]])); }
        // `camino` guarda la curva en curso: si un tramo parte una arista de otro ya hecho, se entera.
        camino.push_back({ pv[0] }); const size_t yo = camino.size() - 1;
        // Una muestra que cayó en otro pliegue (debajo de una escama) queda lejos por la superficie: se salta y se sigue
        // con la siguiente. Solo si ninguna cercana vale se acepta el rodeo largo.
        const size_t np = p.size();
        for (size_t i = 0; i < np;) {
            bool ok = false; size_t sig = i + 1; std::vector<int> t;
            for (int vuelta = 0; vuelta < 2 && !ok; ++vuelta) for (size_t salto = 1; salto <= 12 && i + salto <= np && !ok; ++salto) {
                const size_t j = (i + salto) % np; if (pv[i] == pv[j]) { ok = true; sig = i + salto; t.clear(); break; }
                V3 N = nv[i] + nv[j]; if (len(N) < 0.2) N = nv[i];
                t.assign(1, pv[i]); const double d = len(r.v[pv[j]] - r.v[pv[i]]);
                if (anda(pv[i], pv[j], N, t, vuelta ? 8 * d + 40 : 2.5 * d + 0.8)) { ok = true; sig = i + salto; }
            }
            if (!ok) { err = "the curve could not follow the surface: add a point"; return false; }
            for (size_t k = 1; k < t.size(); ++k) { filo.insert(clave(t[k - 1], t[k])); camino[yo].push_back(t[k]); }
            i = sig;
        }
        // Fuera los picos y las vueltas pequeñas: un vértice repetido cierra un bucle; se quita el trozo corto.
        std::vector<int> c = camino[yo]; while (c.size() > 1 && c.front() == c.back()) c.pop_back();
        auto largo = [&](const std::vector<int> &x, size_t a, size_t b) { double L = 0; for (size_t k = a; k < b; ++k) L += len(r.v[x[(k + 1) % x.size()]] - r.v[x[k % x.size()]]); return L; };
        for (bool otra = true; otra;) {
            otra = false; std::unordered_map<int, size_t> visto;
            for (size_t k = 0; k < c.size(); ++k) {
                auto it = visto.find(c[k]); if (it == visto.end()) { visto[c[k]] = k; continue; }
                const size_t a = it->second; const double L = largo(c, a, k), T = largo(c, 0, c.size());
                if (std::min(L, T - L) > std::max(2.5, 0.06 * T)) { err = "the curve crosses itself"; return false; }
                if (L <= T - L) c.erase(c.begin() + a, c.begin() + k); else c = std::vector<int>(c.begin() + a, c.begin() + k);
                otra = true; break;
            }
        }
        if (c.size() < 3) { err = "the curve is too small"; return false; }
        camino[yo] = c;
        rehazFilo();
        return true;
    }
    void rehazFilo() { filo.clear(); for (auto &c : camino) for (size_t i = 0; i < c.size(); ++i) filo.insert(clave(c[i], c[(i + 1) % c.size()])); }

    // ── la tapa ──
    static bool plano(const std::vector<V3> &a, const V3 &n, Tapa &t) {
        t.n = n; t.u = unit(std::abs(n.z) < 0.9 ? cross({ 0, 0, 1 }, n) : cross({ 1, 0, 0 }, n)); t.w = cross(n, t.u);
        t.c = {}; for (const V3 &p : a) t.c = t.c + p; t.c = t.c * (1. / a.size());
        t.pol.clear(); for (const V3 &p : a) t.pol.push_back({ dot(p - t.c, t.u), dot(p - t.c, t.w) });
        return areaPol(t.pol) > 0 && cruces(t.pol) == 0;
    }
    /// Rectángulo de ocho puntos girado en su sitio (antihorario); los de ±xi son donde nacen los brazos del clip.
    static std::vector<P2> rect8(const Conector &k, double hx, double hy, double xi) {
        const double g = k.giro * PI_ / 180, C = std::cos(g), S = std::sin(g); std::vector<P2> p;
        for (const P2 &q : { P2{ hx, -hy }, P2{ hx, hy }, P2{ xi, hy }, P2{ -xi, hy }, P2{ -hx, hy }, P2{ -hx, -hy }, P2{ -xi, -hy }, P2{ xi, -hy } }) p.push_back({ k.uv.x + q.x * C - q.y * S, k.uv.y + q.x * S + q.y * C });
        return p;
    }
    /// Lo que el conector ocupa en la tapa (el hueco, con su boca).
    /// Círculo de verdad: los lados, no las esquinas, a distancia R (48 lados).
    static std::vector<P2> ronda(const Conector &k, double R, int n = 48) { std::vector<P2> p; R /= std::cos(PI_ / n); for (int i = 0; i < n; ++i) { const double a = 2 * PI_ * i / n; p.push_back({ k.uv.x + R * std::cos(a), k.uv.y + R * std::sin(a) }); } return p; }
    /// Como `ronda`, en gota: hacia el cielo acaba en punta a 45°. Un agujero de lado se imprime así sin soporte dentro.
    static std::vector<P2> gota(const Conector &k, double R) {
        if (k.arriba < 0) return ronda(k, R); std::vector<P2> p; const int n = 48; const double Q = R / std::cos(PI_ / n);
        for (int i = 0; i < n; ++i) { const double f = 2 * PI_ * i / n, d = std::min(f, 2 * PI_ - f), r = d < PI_ / 4 - 1e-9 ? Q / std::cos(PI_ / 4 - d) : Q; p.push_back({ k.uv.x + r * std::cos(k.arriba + f), k.uv.y + r * std::sin(k.arriba + f) }); }
        return p;
    }
    /// El mismo círculo empezando por arriba, para que case punto a punto con la gota.
    static std::vector<P2> ronda0(const Conector &k, double R) { std::vector<P2> p; const int n = 48; const double Q = R / std::cos(PI_ / n), a = std::max(0., k.arriba); for (int i = 0; i < n; ++i) p.push_back({ k.uv.x + Q * std::cos(a + 2 * PI_ * i / n), k.uv.y + Q * std::sin(a + 2 * PI_ * i / n) }); return p; }
    /// El cielo en el plano de la tapa, si el hueco de la pieza que se queda (que se imprime como está) sale más de lado que de pie.
    static double cielo(const Tapa &t) { const double x = t.u.z, y = t.w.z; if (std::hypot(x, y) < 0.7) return -1; const double a = std::atan2(y, x); return a < 0 ? a + 2 * PI_ : a; }
    static std::vector<P2> boca(const Conector &k) { if (k.marca) return ronda(k, k.radio, 16); if (k.iman) return gota(k, huecoIman(k)[0].x); if (!k.clic) return huella(k, k.holgura); const Clip c(k); const auto h = c.hueco(); return rect8(k, h[0][0], h[0][1], c.dentro()); }
    static std::vector<P2> huella(const Conector &k, double extra) {   // horaria no: antihoraria
        std::vector<P2> p; const double r = (k.radio + extra / std::cos(PI_ / k.lados)), g = k.giro * PI_ / 180;
        for (int i = 0; i < k.lados; ++i) { const double a = g + 2 * PI_ * i / k.lados; p.push_back({ k.uv.x + r * std::cos(a), k.uv.y + r * std::sin(a) }); }
        return p;
    }
    /// Triangula el plano de la tapa (con los anillos de los conectores como vértices), pone las alturas y la pasa a 3D.
    bool hazTapa(Tapa &t, double abomba, double lado) {
        const double banda = t.holgura > 0 ? std::clamp(2 * t.holgura, 0.4, 1.5) : 0;
        const size_t na = t.anillo.size();
        std::vector<P2> P = t.pol; std::vector<int> ext(na); for (size_t i = 0; i < na; ++i) ext[i] = int(i);
        std::vector<Tri> F;
        if (!orejas(P, ext, {}, F)) return false;
        Red q; { std::vector<V3> v3; for (auto &p : P) v3.push_back({ p.x, p.y, 0 }); q.haz(v3, F); std::fill(q.orig.begin(), q.orig.end(), 0); }
        auto todas = [&] { std::vector<int> c(q.tri.size()); for (size_t i = 0; i < c.size(); ++i) c[i] = int(i); return c; };
        ordena(q, todas(), {}, true);
        P2 lo{ 1e300, 1e300 }, hi{ -1e300, -1e300 }; for (auto &p : P) { lo.x = std::min(lo.x, p.x); lo.y = std::min(lo.y, p.y); hi.x = std::max(hi.x, p.x); hi.y = std::max(hi.y, p.y); }
        const double A = areaPol(P); double per = 0; for (size_t i = 0; i < na; ++i) per += std::hypot(P[i].x - P[(i + 1) % na].x, P[i].y - P[(i + 1) % na].y);
        const double h = lado > 0 ? lado : std::max({ std::sqrt(A / (t.plana ? 2500 : 1200)), (t.plana ? 0.5 : 0.8) * per / na, 0.15 });
        int ult = 0;
        auto mete2 = [&](const P2 &p, double minimo) {
            int f = std::min(ult, q.caras() - 1);
            for (int paso = 0; paso < 20000; ++paso) {   // paseo hasta la cara que lo contiene
                int sale = -1; double peor = -1e-12;
                for (int k = 0; k < 3; ++k) { const V3 &a = q.v[q.tri[3 * f + k]], &b = q.v[q.tri[3 * f + (k + 1) % 3]]; const double s = area2({ a.x, a.y }, { b.x, b.y }, p) / std::max(1e-300, len(b - a)); if (s < peor && q.gem[3 * f + k] >= 0) { peor = s; sale = 3 * f + k; } }
                if (sale < 0) break; f = q.gem[sale] / 3;
            }
            double as[3]; for (int k = 0; k < 3; ++k) { const V3 &a = q.v[q.tri[3 * f + k]], &b = q.v[q.tri[3 * f + (k + 1) % 3]]; as[k] = area2({ a.x, a.y }, { b.x, b.y }, p) / std::max(1e-300, len(b - a)); if (as[k] < -1e-9) return -1; }
            for (int k = 0; k < 3; ++k) { const V3 &a = q.v[q.tri[3 * f + k]]; const double d = std::hypot(a.x - p.x, a.y - p.y); if (d < minimo) return -1; if (d < 1e-9) return q.tri[3 * f + k]; }
            const int kk = as[0] <= as[1] && as[0] <= as[2] ? 0 : as[1] <= as[2] ? 1 : 2; int m;
            const size_t n0 = q.tri.size();
            if (as[kk] < 1e-7) { if (q.gem[3 * f + kk] < 0) return -1; const int g = q.gem[3 * f + kk] / 3; m = q.parteArista(3 * f + kk, { p.x, p.y, 0 }); std::vector<int> c; for (int x : { f, g }) for (int k = 0; k < 3; ++k) c.push_back(3 * x + k); for (size_t x = n0; x < q.tri.size(); ++x) c.push_back(int(x)); ordena(q, c, {}, true); }
            else { m = q.parteCara(f, { p.x, p.y, 0 }); std::vector<int> c{ 3 * f, 3 * f + 1, 3 * f + 2 }; for (size_t x = n0; x < q.tri.size(); ++x) c.push_back(int(x)); ordena(q, c, {}, true); }
            ult = q.sale[m] / 3; return m;
        };
        // Con holgura, una fila de puntos paralela al borde: la bajada queda como un chaflán limpio y no en dientes.
        if (banda > 0) {
            std::vector<double> ac(na + 1, 0); for (size_t i = 0; i < na; ++i) ac[i + 1] = ac[i] + std::hypot(P[(i + 1) % na].x - P[i].x, P[(i + 1) % na].y - P[i].y);
            const int k = std::max(8, int(per / (banda * 0.6))); size_t i = 0;
            for (int j = 0; j < k; ++j) {
                const double s = per * (j + 0.5) / k; while (i + 1 < na && ac[i + 1] < s) ++i;
                const P2 &a = P[i], &b = P[(i + 1) % na]; const double L = std::max(1e-12, ac[i + 1] - ac[i]), w = std::clamp((s - ac[i]) / L, 0., 1.);
                const P2 p{ a.x + (b.x - a.x) * w - (b.y - a.y) / L * banda, a.y + (b.y - a.y) * w + (b.x - a.x) / L * banda };
                if (dentroPol(P, p) && distPol(P, p) > 0.85 * banda) mete2(p, 0.25 * banda);
            }
        }
        // Base plana: el pie de la pared, punto a punto a lo largo de la curva; si no, entre la rejilla saldría en dientes.
        std::vector<int> pies;
        if (t.plana) {
            std::vector<double> za(na); double zm = 1e300; for (size_t i = 0; i < na; ++i) { za[i] = t.sg * dot(r.v[t.anillo[i]] - t.c, t.n); zm = std::min(zm, za[i]); }
            const double S = zm - t.hondo, k = std::tan(std::clamp(t.pared, 10., 89.) * PI_ / 180); std::vector<double> ac(na + 1, 0); for (size_t i = 0; i < na; ++i) ac[i + 1] = ac[i] + std::hypot(P[(i + 1) % na].x - P[i].x, P[(i + 1) % na].y - P[i].y);
            size_t i = 0; for (double s = 0; s < per;) {
                while (i + 1 < na && ac[i + 1] < s) ++i; const P2 &a = P[i], &b = P[(i + 1) % na]; const double L = std::max(1e-12, ac[i + 1] - ac[i]), w = std::clamp((s - ac[i]) / L, 0., 1.), e = (za[i] * (1 - w) + za[(i + 1) % na] * w - S) / k;
                s += std::clamp(0.8 * e, 0.45, 1.5); const auto en = [&](double x) { return P2{ a.x + (b.x - a.x) * w - (b.y - a.y) / L * x, a.y + (b.y - a.y) * w + (b.x - a.x) / L * x }; };
                double e0 = e, e1 = e, g = muro(P, za, k, en(e)) - S; for (int v = 0; v < 12 && g > 1e-4; ++v) { e0 = e1; e1 += std::max(0.02, 1.2 * g / k); g = muro(P, za, k, en(e1)) - S; } if (g > 1e-4) continue;   // los vecinos más altos la llevan más adentro
                for (int v = 0; v < 14 && e1 > e0; ++v) { const double x = (e0 + e1) / 2; (muro(P, za, k, en(x)) - S > 0 ? e0 : e1) = x; }
                const P2 p = en(e1); if (e1 < 0.1 || e1 > 3 * e + 3) continue; if (dentroPol(P, p) && std::abs(muro(P, za, k, p) - S) < 0.01 * std::max(1., k)) { const int m = mete2(p, 0.3 * std::min(e, 1.)); if (m >= int(na)) pies.push_back(m); }
            }
        }
        int fila = 0;
        for (double y = lo.y + h / 2; y < hi.y; y += h * 0.866, ++fila) for (double x = lo.x + (fila % 2 ? h : h / 2); x < hi.x; x += h) {
            const P2 p{ x, y }; if (dentroPol(P, p) && distPol(P, p) > std::max(0.45 * h, banda > 0 ? 1.5 * banda : 0)) mete2(p, 0.4 * h);
        }
        // Alturas: la membrana más tensa que pasa por la curva (Laplace), más el abombado (Poisson, máximo 1).
        size_t nv = q.v.size(); std::vector<double> z(nv, 0), b(nv, 0);
        for (size_t i = 0; i < na; ++i) z[i] = dot(r.v[t.anillo[i]] - t.c, t.n);
        if (t.plana) {   // base plana: de cada punto de la curva baja una pared inclinada hasta el suelo; donde se cruzan, manda la más alta
            std::vector<double> za(na); double zm = 1e300; for (size_t i = 0; i < na; ++i) { za[i] = t.sg * z[i]; zm = std::min(zm, za[i]); }
            const double S = zm - t.hondo, k = std::tan(std::clamp(t.pared, 10., 89.) * PI_ / 180);
            auto g = [&](double x, double y) { return muro(P, za, k, { x, y }) - S; };   // > 0: pared; < 0: suelo
            std::vector<double> d(nv); for (size_t i = 0; i < na; ++i) d[i] = za[i] - S; for (size_t i = na; i < nv; ++i) d[i] = g(q.v[i].x, q.v[i].y); for (int i : pies) d[i] = 0;
            // El pie de la pared entra en la malla como una línea: el suelo queda plano de verdad y su borde limpio.
            std::vector<std::pair<int, int>> cr; for (int i = 0; i < int(q.tri.size()); ++i) if (q.gem[i] > i && (d[q.tri[i]] > 0) != (d[q.tri[Red::sig(i)]] > 0)) cr.push_back({ q.tri[i], q.tri[Red::sig(i)] });
            std::unordered_set<int> pie(pies.begin(), pies.end()); std::vector<int> ab;
            for (auto &e : cr) {
                const int i = q.arista(e.first, e.second, ab); if (i < 0 || q.gem[i] < 0) continue; const V3 a = q.v[e.first], c = q.v[e.second]; double x = 0, y = 1; const bool s0 = d[e.first] > 0;
                for (int v = 0; v < 30; ++v) { const double m = (x + y) / 2; ((g(a.x + (c.x - a.x) * m, a.y + (c.y - a.y) * m) > 0) == s0 ? x : y) = m; }
                if (x < 0.03 || x > 0.97) { const int m = x < 0.5 ? e.first : e.second; if (m >= int(na)) { d[m] = 0; pie.insert(m); } continue; }
                const int m = q.parteArista(i, a + (c - a) * x); d.push_back(0); pie.insert(m);
            }
            std::unordered_set<uint64_t> fijas; for (int i = 0; i < int(q.tri.size()); ++i) if (pie.count(q.tri[i]) && pie.count(q.tri[Red::sig(i)])) fijas.insert(clave(q.tri[i], q.tri[Red::sig(i)]));
            q.orig.assign(size_t(q.caras()), 0); ordena(q, todas(), fijas, true); t.pie.clear(); for (uint64_t k : fijas) t.pie.push_back({ int(k >> 32), int(uint32_t(k)) }); std::sort(t.pie.begin(), t.pie.end());
            nv = q.v.size(); z.resize(nv); b.assign(nv, 0); for (size_t i = na; i < nv; ++i) z[i] = t.sg * (S + std::max(0., d[i]));
            if (t.suave > 0) { std::vector<double> zt(nv, 0); for (size_t i = 0; i < na; ++i) zt[i] = z[i]; resuelve(q, na, zt, false); for (size_t i = na; i < nv; ++i) { const double k = std::min(1., distPol(P, { q.v[i].x, q.v[i].y }) / t.suave), w = k * k * (3 - 2 * k), y = zt[i] * (1 - w) + z[i] * w; if (t.sg * y > S + 1e-6) { z[i] = y; d[i] = std::max(d[i], 1e-3); } } }
            // En los pliegues (la punta de un mechón, el borde de una oreja) la pared asomaría unas décimas: ahí cada punto se arrima,
            // a lo largo de la salida, a lo macizo más cercano. Los del suelo solo pueden subir: la base sigue siendo lo más bajo.
            for (size_t i = na; i < nv; ++i) {
                const P2 p{ q.v[i].x, q.v[i].y }; if (distPol(P, p) > 4) continue; const V3 O = t.c + t.u * p.x + t.w * p.y; const double z0 = z[i];
                std::vector<std::pair<double, int>> cz; arbol.rayo(O, t.n, z0 - 400, z0 + 400, [&](int f, double w) { const Tri &y = base.f[f]; cz.push_back({ w, dot(cross(base.v[y[1]] - base.v[y[0]], base.v[y[2]] - base.v[y[0]]), t.n) < 0 ? 1 : -1 }); return true; });
                std::sort(cz.begin(), cz.end()); int w = 0; double e = 0, mejor = 1e9, zz = z0;
                for (auto &k : cz) { const int v = w + k.second; if (w <= 0 && v > 0) e = k.first; if (w > 0 && v <= 0) { const double a = e, b = k.first, g = std::min(0.12, 0.45 * (b - a)), y = std::clamp(z0, a + g, b - g); if (z0 >= a && z0 <= b) { mejor = 0; zz = z0; break; } if (std::abs(y - z0) < mejor) { mejor = std::abs(y - z0); zz = y; } } w = v; }
                if (mejor > 0 && mejor < 1.5 && (d[i] > 0 || t.sg * (zz - z0) > 0)) z[i] = zz;
            }
            t.suelo = t.sg * S; t.apoyo = 0;
            for (int f = 0; f < q.caras(); ++f) { bool en = true; for (int j = 0; j < 3; ++j) en &= std::abs(z[q.tri[3 * f + j]] - t.suelo) < 1e-6; if (en) t.apoyo += len(q.normal(f)) / 2; }
            abomba = 0;
        } else resuelve(q, na, z, false);
        if (std::abs(abomba) > 1e-9) { resuelve(q, na, b, true); double m = 0; for (double x : b) m = std::max(m, x); if (m > 0) for (size_t i = na; i < nv; ++i) z[i] += abomba * b[i] / m; }
        t.v.clear(); t.q.clear(); t.f.clear();
        for (size_t i = 0; i < nv; ++i) { t.q.push_back({ q.v[i].x, q.v[i].y }); t.v.push_back(i < na ? r.v[t.anillo[i]] : t.c + t.u * q.v[i].x + t.w * q.v[i].y + t.n * z[i]); }
        for (int f = 0; f < q.caras(); ++f) t.f.push_back({ q.tri[3 * f], q.tri[3 * f + 1], q.tri[3 * f + 2] });
        t.fijos = t.anillo; t.v0 = t.v; t.f0 = t.f; t.q0 = t.q; t.indexa();
        return true;
    }
    /// Altura de la pared en p: lo más alto que deja la curva `P` (alturas `za`) bajando con pendiente k.
    static double muro(const std::vector<P2> &P, const std::vector<double> &za, double k, const P2 &p, P2 *hacia = nullptr) {
        double m = -1e300; const size_t n = P.size();
        for (size_t i = 0; i < n; ++i) { const size_t j = i + 1 < n ? i + 1 : 0; const P2 &a = P[i], &b = P[j]; const double dx = b.x - a.x, dy = b.y - a.y, l = dx * dx + dy * dy, w = l > 0 ? std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / l, 0., 1.) : 0;
            const double ex = p.x - a.x - w * dx, ey = p.y - a.y - w * dy, h = za[i] * (1 - w) + za[j] * w - k * std::sqrt(ex * ex + ey * ey); if (h > m) { m = h; if (hacia) *hacia = { ex, ey }; } }
        return m;
    }
    static void resuelve(const Red &q, size_t fijos, std::vector<double> &z, bool fuente) {   // gradiente conjugado, pesos de cotangente
        const size_t n = q.v.size(); std::vector<double> peso(q.tri.size()), diag(n, 0), rhs(n, 0);
        for (size_t h = 0; h < q.tri.size(); ++h) {
            const V3 &a = q.v[q.tri[h]], &b = q.v[q.tri[Red::sig(int(h))]], &c = q.v[q.tri[Red::ant(int(h))]];
            const double s = std::max(1e-9, std::abs(cross(a - c, b - c).z)); peso[h] = std::max(1e-6, 0.5 * dot(a - c, b - c) / s);
            diag[q.tri[h]] += peso[h]; diag[q.tri[Red::sig(int(h))]] += peso[h];
            if (fuente) rhs[q.tri[h]] += s / 6;
        }
        auto L = [&](const std::vector<double> &x, std::vector<double> &y) { std::fill(y.begin(), y.end(), 0.); for (size_t h = 0; h < peso.size(); ++h) { const int a = q.tri[h], b = q.tri[Red::sig(int(h))]; const double d = peso[h] * (x[a] - x[b]); y[a] += d; y[b] -= d; } for (size_t i = 0; i < fijos; ++i) y[i] = 0; };
        std::vector<double> R(n), p(n), Ap(n), M(n); L(z, Ap);
        double rz = 0; for (size_t i = 0; i < n; ++i) { R[i] = i < fijos ? 0 : rhs[i] - Ap[i]; M[i] = i < fijos || diag[i] <= 0 ? 0 : R[i] / diag[i]; p[i] = M[i]; rz += R[i] * M[i]; }
        const double fin = rz * 1e-20 + 1e-26;
        for (int it = 0; it < 4000 && rz > fin; ++it) {
            L(p, Ap); double pa = 0; for (size_t i = 0; i < n; ++i) pa += p[i] * Ap[i]; if (pa <= 0) break;
            const double a = rz / pa; double rn = 0;
            for (size_t i = fijos; i < n; ++i) { z[i] += a * p[i]; R[i] -= a * Ap[i]; M[i] = diag[i] > 0 ? R[i] / diag[i] : 0; rn += R[i] * M[i]; }
            const double k = rn / rz; rz = rn; for (size_t i = fijos; i < n; ++i) p[i] = M[i] + k * p[i];
        }
    }
    static double altura(const Tapa &t, const P2 &p, const std::vector<Tri> & = {}) {
        const auto &F = t.f0;
        if (!t.casilla.empty()) { const int x = int((p.x - t.r0.x) / t.rk), y = int((p.y - t.r0.y) / t.rk);
            if (p.x >= t.r0.x && p.y >= t.r0.y && x < t.rx && y < t.ry) for (int i : t.casilla[size_t(y) * t.rx + x]) {
                const Tri &f = F[i]; const P2 &a = t.q0[f[0]], &b = t.q0[f[1]], &c = t.q0[f[2]]; const double A = area2(a, b, c); if (A <= 0) continue;
                const double u = area2(b, c, p) / A, v = area2(c, a, p) / A, w = 1 - u - v; if (std::min({ u, v, w }) < 0) continue;
                return u * dot(t.v0[f[0]] - t.c, t.n) + v * dot(t.v0[f[1]] - t.c, t.n) + w * dot(t.v0[f[2]] - t.c, t.n); } }
        double mejor = -1e300, z = 0;
        for (const Tri &f : F) {
            const P2 &a = t.q0[f[0]], &b = t.q0[f[1]], &c = t.q0[f[2]]; const double A = area2(a, b, c); if (A <= 0) continue;
            const double x = area2(b, c, p) / A, y = area2(c, a, p) / A, w = 1 - x - y, m = std::min({ x, y, w });
            if (m > mejor) { mejor = m; z = x * dot(t.v0[f[0]] - t.c, t.n) + y * dot(t.v0[f[1]] - t.c, t.n) + w * dot(t.v0[f[2]] - t.c, t.n); if (m >= 0) break; }
        }
        return z;
    }

    Salida corta(const std::vector<Lazo> &lazos, std::vector<Conector> cons, const Opciones &op) {
        Salida s;
        auto falla = [&](const std::string &e, int l) { s.error = e; Aviso a; a.que = e; a.lazo = l; a.grave = true; s.avisos.push_back(a); return s; };
        for (size_t l = 0; l < lazos.size(); ++l) { std::string e; if (!meteLazo(lazos[l], e)) return falla(e, int(l)); }
        // Dos curvas no pueden compartir vértices.
        { std::unordered_map<int, size_t> de; for (size_t l = 0; l < camino.size(); ++l) for (int x : camino[l]) { auto it = de.find(x); if (it != de.end() && it->second != l) return falla("two curves touch each other", int(l)); de[x] = l; } }
        { std::vector<int> c; for (auto &kv : hijas) for (int f : kv.second) for (int k = 0; k < 3; ++k) c.push_back(3 * f + k); ordena(r, c, filo, false); }
        std::vector<int> zona, zcapa; int nz = 0; std::vector<double> az;
        auto zonas = [&] {
            zona.assign(r.caras(), -1); zcapa.clear(); nz = 0; std::vector<int> st;
            for (int i = 0; i < r.caras(); ++i) if (zona[i] < 0) {
                zona[i] = nz; st.push_back(i); zcapa.push_back(capa[r.orig[i]]);
                while (!st.empty()) { const int f = st.back(); st.pop_back(); for (int k = 0; k < 3; ++k) { const int h = 3 * f + k, g = r.gem[h]; if (g < 0 || zona[g / 3] >= 0 || filo.count(clave(r.tri[h], r.tri[Red::sig(h)]))) continue; zona[g / 3] = nz; st.push_back(g / 3); } }
                ++nz;
            }
            // Un vaso: el fondo de dentro y la pared de fuera son la misma pieza aunque no se toquen por la piel.
            std::vector<int> pa(nz); for (int i = 0; i < nz; ++i) pa[i] = i;
            std::function<int(int)> raiz = [&](int x) { while (pa[x] != x) x = pa[x] = pa[pa[x]]; return x; };
            for (const Tapa &t : s.tapas) { if (t.pares.empty()) continue; const int h = r.arista(t.anillo[0], t.anillo[1], tmp); for (auto &e : t.pares) { const int g = r.arista(e.first, e.second, tmp); if (h < 0 || g < 0 || r.gem[h] < 0 || r.gem[g] < 0) continue; pa[raiz(zona[g / 3])] = raiz(zona[h / 3]); pa[raiz(zona[r.gem[g] / 3])] = raiz(zona[r.gem[h] / 3]); } }
            std::vector<int> nue(nz, -1), zc; int k = 0; for (int i = 0; i < nz; ++i) if (raiz(i) == i) { nue[i] = k++; zc.push_back(zcapa[i]); }
            if (k < nz) { for (int &z : zona) z = nue[raiz(z)]; zcapa = zc; nz = k; }
            az.assign(nz, 0); for (int f = 0; f < r.caras(); ++f) az[zona[f]] += len(r.normal(f)); };
        zonas();
        // De qué lado está el suelo con el que la pieza se apoya hoy: ese se queda, y el otro se lleva la base plana.
        std::vector<double> bz; double zmin = 1e300; for (const V3 &p : base.v) zmin = std::min(zmin, p.z);
        auto suelos = [&] { bz.assign(nz, 0); for (int f = 0; f < r.caras(); ++f) { const V3 n = r.normal(f); const double A = len(n); if (n.z < -0.98 * A && std::max({ r.v[r.tri[3 * f]].z, r.v[r.tri[3 * f + 1]].z, r.v[r.tri[3 * f + 2]].z }) < zmin + 0.3) bz[zona[f]] += A / 2; } };
        std::vector<char> tocada(ncapas, 0); std::vector<Tapa> prov; std::vector<std::vector<V3>> anillos;
        for (size_t l = 0; l < camino.size(); ++l) {   // primero todas tensas; las de base plana se rehacen después sabiendo dónde están las demás
            Tapa t; t.anillo = camino[l]; t.capa = capa[r.orig[r.sale[t.anillo[0]] / 3]]; t.holgura = lazos[l].holgura > 0 ? lazos[l].holgura : op.holgura;
            // La tapa mira a +n; con el anillo antihorario visto desde +n, la zona de la izquierda (la de la media arista) es la que queda dentro del dibujo… en la piel.
            std::vector<V3> a; for (int x : t.anillo) a.push_back(r.v[x]);
            V3 c{}, n{}; for (const V3 &p : a) c = c + p; c = c * (1. / a.size());
            for (size_t i = 0; i < a.size(); ++i) n = n + cross(a[i] - c, a[(i + 1) % a.size()] - c);
            n = unit(n);
            bool ok = plano(a, n, t);
            if (!ok) {   // vista de frente se cruza: la dirección más parecida en que no
                std::vector<std::pair<double, V3>> D; for (int i = 0; i < 400; ++i) { const double z = 1 - (i + 0.5) / 400, g = i * 2.399963229728653, q = std::sqrt(1 - z * z); const V3 u = unit(std::abs(n.z) < 0.9 ? cross({ 0, 0, 1 }, n) : cross({ 1, 0, 0 }, n)), w = cross(n, u); D.push_back({ z, unit(n * z + u * (q * std::cos(g)) + w * (q * std::sin(g))) }); }
                std::sort(D.begin(), D.end(), [](const auto &x, const auto &y) { return x.first > y.first; });
                for (auto &d : D) if (d.first > 0.25 && (ok = plano(a, d.second, t))) break;
            }
            if (!ok) {   // dónde se cruza, vista de frente: ahí hay que moverla
                std::vector<V3> don; const size_t m = a.size(); plano(a, n, t);
                for (size_t i = 0; i < m && don.size() < 200; ++i) for (size_t j = i + 2; j < m; ++j) { if (i == 0 && j + 1 == m) continue; const P2 &p = t.pol[i], &q = t.pol[(i + 1) % m], &x = t.pol[j], &y = t.pol[(j + 1) % m]; if (std::max(p.x, q.x) < std::min(x.x, y.x) || std::max(x.x, y.x) < std::min(p.x, q.x) || std::max(p.y, q.y) < std::min(x.y, y.y) || std::max(x.y, y.y) < std::min(p.y, q.y)) continue; if ((area2(p, q, x) >= 0) != (area2(p, q, y) >= 0) && (area2(x, y, p) >= 0) != (area2(x, y, q) >= 0)) { don.push_back(a[i]); don.push_back(a[j]); } }
                falla(don.empty() ? "the curve is too twisted for one cap: use fewer turns, or two cuts" : "the curve folds over itself at the red points: move it there, or use two cuts", int(l)); s.avisos.back().donde = don; return s;
            }
            const int h = r.arista(t.anillo[0], t.anillo[1], tmp); if (h < 0 || r.gem[h] < 0) return falla("the curve runs along an open edge of the mesh", int(l));
            t.izq = zona[h / 3]; t.der = zona[r.gem[h] / 3]; tocada[zcapa[t.izq]] = 1;
            if (!hazTapa(t, az[t.izq] >= az[t.der] ? lazos[l].abomba : -lazos[l].abomba, op.malla)) return falla("the cap could not be built on this curve", int(l));
            prov.push_back(std::move(t)); anillos.push_back(std::move(a));
        }
        suelos();
        for (size_t l = 0; l < camino.size(); ++l) {   // hacia dónde sale la pieza que se lleva la base
            auto lado = [&](int z0) { std::vector<char> v(nz, 0); std::vector<int> st{ z0 }; v[z0] = 1; double A = 0; while (!st.empty()) { const int x = st.back(); st.pop_back(); A += bz[x]; for (size_t j = 0; j < prov.size(); ++j) if (j != l) for (int y : { prov[j].izq == x ? prov[j].der : -1, prov[j].der == x ? prov[j].izq : -1 }) if (y >= 0 && !v[y]) { v[y] = 1; st.push_back(y); } } return A; };
            Tapa &t = prov[l]; const double bi = lado(t.izq), bd = lado(t.der); t.sg = bi > 4 * bd + 1 ? -1 : bd > 4 * bi + 1 ? 1 : az[t.izq] <= az[t.der] ? 1 : -1;
        }
        for (size_t l = 0; l < camino.size(); ++l) {
            Tapa &t = prov[l]; { const int h = r.arista(t.anillo[0], t.anillo[1], tmp); if (h < 0 || r.gem[h] < 0) return falla("the curve runs along an open edge of the mesh", int(l)); t.anillo = camino[l]; t.izq = zona[h / 3]; t.der = zona[r.gem[h] / 3]; }
            if (lazos[l].forma) basePlana(s, prov, l, lazos[l], cons, op, zona);
            const int antes = r.caras(); ahueca(t); s.tapas.push_back(t); if (r.caras() != antes) zonas();   // también si al final no hubo hueco: la malla tiene caras nuevas
        }
        for (size_t l = 0; l < s.tapas.size(); ++l) { Tapa &t = s.tapas[l]; const int h = r.arista(t.anillo[0], t.anillo[1], tmp); t.izq = zona[h / 3]; t.der = zona[r.gem[h] / 3]; if (t.izq == t.der) {
            // ¿Está en la pared de dentro de un tubo? Hacia el centro de la tapa no hay carne.
            int aire = 0, n = 0; const size_t na = t.anillo.size(); for (size_t i = 0; i < na; i += std::max<size_t>(1, na / 40)) { const V3 p = t.v0[i], q = t.v0[(i + 1) % na], g = p + unit(cross(t.n, q - p)) * 0.3; ++n; aire += !arbol.dentro(g); }
            if (3 * aire > 2 * n) return falla("this curve is on the inner wall: draw it on the outside, the inside is cut on its own", int(l));
            // Por dónde siguen unidos los dos lados (un mechón, un asa): donde la tapa cruza la piel y nadie la ha cortado.
            std::vector<V3> den, fue; double z0 = 1e300, z1 = -1e300; for (const V3 &p : t.v0) { const double z = dot(p - t.c, t.n); z0 = std::min(z0, z); z1 = std::max(z1, z); }
            std::unordered_map<int, double> val; const auto f = [&](int x) { auto it = val.find(x); if (it != val.end()) return it->second; const double d = lado(t, r.v[x], z0, z1); val[x] = d; return d; };
            for (int i = 0; i < int(r.tri.size()); ++i) { const int a = r.tri[i], b = r.tri[Red::sig(i)]; if (a > b || capa[r.orig[i / 3]] != t.capa) continue; const double u = f(a), w = f(b); if ((u > 0) == (w > 0) || std::min(std::abs(u), std::abs(w)) < 1e-6) continue;
                const V3 p = r.v[a] + (r.v[b] - r.v[a]) * (u / (u - w)); const P2 q{ dot(p - t.c, t.u), dot(p - t.c, t.w) }; if (distPol(t.pol, q) < 0.1) continue; (dentroPol(t.pol, q) ? den : fue).push_back(p); }
            falla("this curve does not separate the part on its own: another curve is needed, by the red points", int(l)); s.avisos.back().donde = den.size() > 2 ? den : fue; return s; } }
        tocada.assign(ncapas, 0); for (auto &t : s.tapas) tocada[zcapa[t.izq]] = 1;
        // La zona de la media arista a0→a1 queda a su izquierda. La tapa de esa zona tiene que recorrer a1→a0: va del revés (mira a -n).
        // Por tanto la zona izq está al lado +n de la tapa, y la der (tapa del derecho) al lado -n.
        revisa(s, tocada);
        for (Tapa &t : s.tapas) for (bool mas : { true, false }) if (const double g = t.retira(mas); g != 0) {
            auto &T = t.tope[mas]; T.assign(t.v.size(), 1e9f); const V3 d = t.n * (g > 0 ? 1 : -1);
            for (size_t i = t.fijos.size(); i < t.v.size(); ++i) { double m = 1e9; arbol.rayo(t.v[i], d, 0, 2.5 * std::abs(g), [&](int, double w) { m = std::min(m, w); return true; }); if (m < 1e8) T[i] = float(0.4 * m); }
        }
        conectores(s, cons, op);
        std::vector<Parche> parches; for (size_t l = 0; l < s.tapas.size(); ++l) for (int k : s.tapas[l].cruza) if (!tocada[k]) cortaCapa(s, int(l), k, op, parches);
        if (!parches.empty()) { zonas(); for (Tapa &t : s.tapas) { const int h = r.arista(t.anillo[0], t.anillo[1], tmp); t.izq = zona[h / 3]; t.der = zona[r.gem[h] / 3]; } }
        // Las cáscaras sueltas que ninguna curva toca van con la pieza que las contiene, o con la más cercana.
        // Dos cáscaras que se tocan (el cuello y el traje) son la misma pieza mientras ninguna tapa las separe.
        std::vector<int> grupo(nz); for (int i = 0; i < nz; ++i) grupo[i] = i;
        const auto raizG = [&](int x) { while (grupo[x] != x) x = grupo[x] = grupo[grupo[x]]; return x; }; std::vector<int> enteras; const std::vector<int> pega = contactos(s, zona, zcapa, nz, grupo, enteras);
        if (!enteras.empty()) { Aviso a; a.que = "another shell of the object touches both pieces and is not cut: it stays whole. Join the shells first to cut it too"; a.lazo = enteras[0]; s.avisos.push_back(a); }
        std::vector<int> pieza(nz, -1); int np = 0;
        for (int z = 0; z < nz; ++z) if (tocada[zcapa[z]]) { const int g = raizG(z); if (pieza[g] < 0) pieza[g] = np++; pieza[z] = pieza[g]; }
        s.piezas.resize(np);
        std::vector<int> primera(nz, -1); for (int f = 0; f < r.caras(); ++f) if (primera[zona[f]] < 0) primera[zona[f]] = f;
        std::vector<char> deCapa(base.f.size()); for (size_t i = 0; i < base.f.size(); ++i) deCapa[i] = tocada[capa[i]];
        std::vector<int> mapaV;
        std::vector<Arbol> ar(np);
        for (int p = 0; p < np; ++p) montaPieza(s, p, zona, pieza, op);
        for (int p = 0; p < np; ++p) ar[p].haz(s.piezas[p].m.v, s.piezas[p].m.f);
        for (size_t l = 0; l < s.tapas.size(); ++l) { separa(s, int(l), pieza, ar); tumba(s, int(l), pieza); }
        std::vector<int> sueltaDe(nz, -1);
        for (const Parche &q : parches) for (auto &e : q.filo) { const int h = r.arista(e.first, e.second, tmp); if (h < 0) continue; const Tapa &t = s.tapas[q.lazo]; sueltaDe[zona[h / 3]] = pieza[t.izq]; if (r.gem[h] >= 0) sueltaDe[zona[r.gem[h] / 3]] = pieza[t.der]; }
        for (int z = 0; z < nz; ++z) if (pieza[z] < 0 && sueltaDe[z] < 0) {
            if (pega[z] >= 0 && pieza[pega[z]] >= 0) { sueltaDe[z] = pieza[pega[z]]; continue; }
            const int f = primera[z]; const V3 p = (r.v[r.tri[3 * f]] + r.v[r.tri[3 * f + 1]] + r.v[r.tri[3 * f + 2]]) * (1. / 3);
            int m = -1; for (int k = 0; k < np && m < 0; ++k) if (ar[k].dentro(p)) m = k;
            if (m < 0) { double md = 1e300; for (int k = 0; k < np; ++k) { V3 q; double d; ar[k].cerca(p, q, d); if (d < md) { md = d; m = k; } } }
            sueltaDe[z] = m;
        }
        std::vector<std::unordered_map<int, int>> mv(np);
        for (int f = 0; f < r.caras(); ++f) if (sueltaDe[zona[f]] >= 0) {
            const int k = sueltaDe[zona[f]]; Pieza &P = s.piezas[k]; Tri t;
            for (int i = 0; i < 3; ++i) { const int x = r.tri[3 * f + i]; auto it = mv[k].find(x); if (it == mv[k].end()) { it = mv[k].emplace(x, int(P.m.v.size())).first; P.m.v.push_back(r.v[x]); } t[i] = it->second; }
            P.m.f.push_back(t); P.orig.push_back(r.orig[f]);
        }
        for (const Parche &q : parches) for (bool mas : { true, false }) {   // la tapa de cada cáscara cortada, a los dos lados
            const Tapa &t = s.tapas[q.lazo]; const int k = pieza[mas ? t.izq : t.der]; Pieza &P = s.piezas[k]; const V3 g = t.n * t.retira(mas); std::unordered_map<int, int> mia;
            for (Tri f : q.f) { if (mas) std::swap(f[1], f[2]); for (int &x : f) { if (x >= 0) { auto it = mv[k].find(x); if (it == mv[k].end()) { it = mv[k].emplace(x, int(P.m.v.size())).first; P.m.v.push_back(r.v[x]); } x = it->second; } else { auto it = mia.find(x); if (it == mia.end()) { it = mia.emplace(x, int(P.m.v.size())).first; P.m.v.push_back(q.v[-1 - x] + g); } x = it->second; } } P.m.f.push_back(f); P.orig.push_back(-1 - q.capa); }
        }
        for (Tapa &t : s.tapas) { t.izq = pieza[t.izq]; t.der = pieza[t.der]; }
        s.ok = true; return s;
    }

    /// Une en `grupo` las zonas de cáscaras distintas que se tocan, de más a menos contacto y sin juntar nunca los dos lados de una
    /// tapa. Las que no toca ninguna curva no se unen (tienen su propio camino): se devuelve con cuál tienen más contacto.
    std::vector<int> contactos(const Salida &s, const std::vector<int> &zona, const std::vector<int> &zcapa, int nz, std::vector<int> &grupo, std::vector<int> &sueltas) {
        std::vector<int> con(nz, -1); if (ncapas < 2) return con; std::vector<char> toc(ncapas, 0); for (const Tapa &t : s.tapas) toc[zcapa[t.izq]] = 1;
        std::vector<int> de(base.f.size(), -1), cuantas(nz, 0), va(nz, 0); for (int f = 0; f < r.caras(); ++f) { ++cuantas[zona[f]]; if (f < int(base.f.size()) && !hijas.count(f)) de[f] = zona[f]; }
        std::map<std::pair<int, int>, double> A;
        for (int f = 0; f < r.caras(); ++f) {
            const int z = zona[f], paso = std::max(1, cuantas[z] / 400); if (va[z]++ % paso) continue; const V3 c = (r.v[r.tri[3 * f]] + r.v[r.tri[3 * f + 1]] + r.v[r.tri[3 * f + 2]]) * (1. / 3), n = r.normal(f); V3 q; double d2 = 0; const int mia = zcapa[z];
            const auto otra = [&](int x) { return capa[x] != mia; }; const int g = arbol.cerca(c, q, d2, otra); if (g < 0 || de[g] < 0) continue; if (d2 > 0.01 && !arbol.dentro(c, otra)) continue;
            A[{ std::min(z, de[g]), std::max(z, de[g]) }] += len(n) / 2 * paso;
        }
        std::vector<double> mejor(nz, 0); std::vector<std::pair<double, std::pair<int, int>>> o;
        for (auto &k : A) { const int a = k.first.first, b = k.first.second; if (toc[zcapa[a]] && toc[zcapa[b]]) o.push_back({ k.second, k.first }); if (!toc[zcapa[a]] && toc[zcapa[b]] && k.second > mejor[a]) { mejor[a] = k.second; con[a] = b; } if (!toc[zcapa[b]] && toc[zcapa[a]] && k.second > mejor[b]) { mejor[b] = k.second; con[b] = a; } }
        // Una cáscara que toca a las dos piezas de un corte y que ninguna curva corta (el pelo de un busto, si la curva va por la piel): se queda entera con una. Se dice.
        for (int z = 0; z < nz && sueltas.empty(); ++z) if (!toc[zcapa[z]]) for (size_t l = 0; l < s.tapas.size(); ++l) { double a = 0, b = 0; for (auto &k : A) { const int x = k.first.first == z ? k.first.second : k.first.second == z ? k.first.first : -1; if (x == s.tapas[l].izq) a += k.second; else if (x == s.tapas[l].der) b += k.second; } if (std::min(a, b) > std::max(20., 0.05 * std::max(a, b))) { sueltas.push_back(int(l)); break; } }
        std::sort(o.begin(), o.end(), [](const auto &x, const auto &y) { return x.first > y.first; }); const auto raiz = [&](int x) { while (grupo[x] != x) x = grupo[x]; return x; };
        for (auto &k : o) { const int a = raiz(k.second.first), b = raiz(k.second.second); if (a == b || k.first < 1) continue; bool no = false; for (const Tapa &t : s.tapas) { const int i = raiz(t.izq), d = raiz(t.der); no |= (i == a && d == b) || (i == b && d == a); } if (!no) grupo[a] = b; }
        return con;
    }
    /// Si la tapa sale a un hueco de la propia pieza (la boca de un vaso, un tubo), la pared de dentro la corta en un anillo
    /// cerrado: ese anillo entra en la malla como la curva, y la tapa se queda con el agujero. Solo anillos enteros por
    /// dentro del contorno; lo que toca el borde se deja como estaba (y `revisa` lo dirá en rojo).
    bool ahueca(Tapa &t) {
        const int suya = capa[r.orig[r.sale[t.anillo[0]] / 3]]; std::unordered_set<int> borde(t.anillo.begin(), t.anillo.end());
        double zmin = 1e300, zmax = -1e300; P2 lo{ 1e300, 1e300 }, hi{ -1e300, -1e300 };
        for (const V3 &p : t.v) { const double z = dot(p - t.c, t.n); zmin = std::min(zmin, z); zmax = std::max(zmax, z); }
        for (const P2 &p : t.pol) { lo.x = std::min(lo.x, p.x); lo.y = std::min(lo.y, p.y); hi.x = std::max(hi.x, p.x); hi.y = std::max(hi.y, p.y); }
        std::unordered_map<int, double> val; auto f = [&](int x) { auto it = val.find(x); if (it != val.end()) return it->second; double d = lado(t, r.v[x], zmin, zmax); if (std::abs(d) < 1e-7) d = 1e-7; val[x] = d; return d; };
        auto uv = [&](const V3 &p) { return P2{ dot(p - t.c, t.u), dot(p - t.c, t.w) }; };
        struct Cr { V3 p; int gr; bool mal; }; std::unordered_map<uint64_t, Cr> cr; std::vector<int> pa;
        std::function<int(int)> raiz = [&](int x) { while (pa[x] != x) x = pa[x] = pa[pa[x]]; return x; };
        const int n0 = r.caras(); std::vector<int> cruzan;
        for (int i = 0; i < n0; ++i) if (capa[r.orig[i]] == suya) {
            const int a = r.tri[3 * i], b = r.tri[3 * i + 1], c = r.tri[3 * i + 2]; const V3 *q[3] = { &r.v[a], &r.v[b], &r.v[c] };
            double z0 = 1e300, z1 = -1e300, x0 = 1e300, x1 = -1e300, y0 = 1e300, y1 = -1e300; for (auto *p : q) { const double z = dot(*p - t.c, t.n); const P2 g = uv(*p); z0 = std::min(z0, z); z1 = std::max(z1, z); x0 = std::min(x0, g.x); x1 = std::max(x1, g.x); y0 = std::min(y0, g.y); y1 = std::max(y1, g.y); }
            if (z0 > zmax || z1 < zmin || x0 > hi.x || x1 < lo.x || y0 > hi.y || y1 < lo.y) continue;
            const bool sa = f(a) > 0, sb = f(b) > 0, sc = f(c) > 0; if (sa == sb && sb == sc) continue;
            cruzan.push_back(i);
        }
        for (int i : cruzan) for (int j = 0; j < 3; ++j) {
            const int a = r.tri[3 * i + j], b = r.tri[3 * i + (j + 1) % 3]; if (borde.count(a) || borde.count(b) || (f(a) > 0) == (f(b) > 0) || cr.count(clave(a, b))) continue;
            const V3 A = r.v[a], B = r.v[b]; double x = 0, y = 1; const bool sa = f(a) > 0; for (int q = 0; q < 34; ++q) { const double m = (x + y) / 2; ((lado(t, A + (B - A) * m, zmin, zmax) > 0) == sa ? x : y) = m; }
            const V3 p = A + (B - A) * std::clamp(x, 1e-4, 1 - 1e-4); if (!dentroPol(t.pol, uv(p))) continue;
            cr[clave(a, b)] = { p, int(pa.size()), filo.count(clave(a, b)) > 0 }; pa.push_back(int(pa.size()));
        }
        if (cr.size() < 3) return false;
        // Juntos los cruces de una misma cara; una cara con uno dentro y otro fuera (o pegada al borde) estropea su anillo.
        std::vector<char> malo(pa.size(), 0); for (auto &k : cr) malo[k.second.gr] = k.second.mal;
        std::vector<std::pair<int, int>> junta; std::vector<int> mal1;
        for (int i : cruzan) { int g[3], n = 0; bool toca = false; for (int j = 0; j < 3; ++j) { const int a = r.tri[3 * i + j], b = r.tri[3 * i + (j + 1) % 3]; toca |= borde.count(a) > 0; auto it = cr.find(clave(a, b)); if (it != cr.end()) g[n++] = it->second.gr; if (r.gem[3 * i + j] < 0 && it != cr.end()) toca = true; } if (n == 2 && !toca) junta.push_back({ g[0], g[1] }); else for (int j = 0; j < n; ++j) mal1.push_back(g[j]); }
        for (auto &j : junta) pa[raiz(j.first)] = raiz(j.second);
        for (int m : mal1) malo[m] = 1;
        std::vector<char> grupoMalo(pa.size(), 0); std::vector<int> cuantos(pa.size(), 0); for (size_t i = 0; i < pa.size(); ++i) { if (malo[i]) grupoMalo[raiz(int(i))] = 1; ++cuantos[raiz(int(i))]; }
        // Cada anillo, antes de tocar la malla: tiene que ser un agujero (el lado + a la izquierda lo recorre horario).
        std::unordered_set<int> nuevos; std::vector<std::pair<uint64_t, V3>> orden;
        for (auto &k : cr) { const int g = raiz(k.second.gr); if (!grupoMalo[g] && cuantos[g] >= 3) orden.push_back({ k.first, k.second.p }); }
        if (std::getenv("CORTE_DEPURA")) std::fprintf(stderr, "ahueca: cruces %zu en caras %zu, malos %zu, quedan %zu\n", cr.size(), cruzan.size(), mal1.size(), orden.size());
        if (orden.empty()) return false;
        std::sort(orden.begin(), orden.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
        for (auto &k : orden) { const int a = int(k.first >> 32), b = int(uint32_t(k.first)); const int h = r.arista(a, b, tmp); if (h < 0) continue; const int m = r.parteArista(h, k.second); nuevos.insert(m); val[m] = 0; }
        std::unordered_map<int, int> sig; std::vector<int> ab;
        for (int m : nuevos) { r.abanico(m, ab); for (int h : ab) { const int b = r.tri[Red::sig(h)], z = r.tri[Red::ant(h)]; if (nuevos.count(b) && !nuevos.count(z) && f(z) > 0) sig[m] = b; } }
        std::vector<std::vector<int>> an; std::unordered_set<int> visto;
        for (auto &k : sig) if (!visto.count(k.first)) { std::vector<int> a; int x = k.first; while (sig.count(x) && visto.insert(x).second) { a.push_back(x); x = sig[x]; } if (x == k.first && a.size() >= 3) an.push_back(a); }
        std::vector<std::vector<int>> buenos;
        for (auto &a : an) { std::vector<P2> p; for (int x : a) p.push_back(uv(r.v[x])); if (areaPol(p) < 0 && cruces(p) == 0) buenos.push_back(a); }
        if (std::getenv("CORTE_DEPURA")) { std::fprintf(stderr, "ahueca: cruces %zu, buenos %zu, anillos %zu, valen %zu\n", cr.size(), orden.size(), an.size(), buenos.size()); for (auto &x : an) { std::vector<P2> q; for (int y : x) q.push_back(uv(r.v[y])); std::fprintf(stderr, "  anillo %zu area %.3f cruces %d\n", x.size(), areaPol(q), cruces(q)); } }
        if (buenos.empty() || buenos.size() != an.size()) return false;   // islas dentro del hueco: no se intenta
        // La tapa otra vez, con los agujeros y los puntos de dentro que siguen valiendo.
        const size_t na = t.anillo.size(); std::vector<P2> Q = t.pol; std::vector<int> ext(na), fij = t.anillo; for (size_t i = 0; i < na; ++i) ext[i] = int(i);
        std::vector<std::vector<int>> hue; std::vector<std::vector<P2>> hp; std::vector<V3> V(t.v.begin(), t.v.begin() + long(na));
        for (auto &a : buenos) { hue.emplace_back(); hp.emplace_back(); for (int x : a) { hue.back().push_back(int(Q.size())); Q.push_back(uv(r.v[x])); hp.back().push_back(Q.back()); fij.push_back(x); V.push_back(r.v[x]); } }
        std::vector<Tri> F; if (!orejas(Q, ext, hue, F)) return false;
        Red q; { std::vector<V3> v3; for (auto &p : Q) v3.push_back({ p.x, p.y, 0 }); q.haz(v3, F); std::fill(q.orig.begin(), q.orig.end(), 0); }
        { std::vector<int> c(q.tri.size()); for (size_t i = 0; i < c.size(); ++i) c[i] = int(i); ordena(q, c, {}, true); }
        const double paso = std::sqrt(std::max(1e-9, areaPol(t.pol) / std::max<size_t>(1, t.q.size() - na)));
        std::vector<int> aqui(t.q0.size(), -1);
        for (size_t i = na; i < t.q.size(); ++i) {
            const P2 &p = t.q[i]; bool ok = true; for (auto &h : hp) if (dentroPol(h, p) || distPol(h, p) < 0.3 * paso) { ok = false; break; } if (!ok) continue;
            int g = -1; for (int x = 0; x < q.caras() && g < 0; ++x) { const V3 &a = q.v[q.tri[3 * x]], &b = q.v[q.tri[3 * x + 1]], &c = q.v[q.tri[3 * x + 2]]; if (area2({ a.x, a.y }, { b.x, b.y }, p) > 1e-9 && area2({ b.x, b.y }, { c.x, c.y }, p) > 1e-9 && area2({ c.x, c.y }, { a.x, a.y }, p) > 1e-9) g = x; } if (g < 0) continue;
            const size_t m0 = q.tri.size(); aqui[i] = q.parteCara(g, { p.x, p.y, 0 }); V.push_back(t.v[i]);
            std::vector<int> c{ 3 * g, 3 * g + 1, 3 * g + 2 }; for (size_t y = m0; y < q.tri.size(); ++y) c.push_back(int(y)); ordena(q, c, {}, true);
        }
        for (auto &e : t.pie) if (aqui[e.first] >= 0 && aqui[e.second] >= 0) recupera(q, aqui[e.first], aqui[e.second]);
        for (auto &a : buenos) for (size_t i = 0; i < a.size(); ++i) { const int x = a[i], y = a[(i + 1) % a.size()]; filo.insert(clave(x, y)); t.pares.push_back({ x, y }); }
        t.fijos = fij; t.huecos = hue; t.v = V; t.q.clear(); for (auto &p : q.v) t.q.push_back({ p.x, p.y });
        t.f.clear(); for (int g = 0; g < q.caras(); ++g) t.f.push_back({ q.tri[3 * g], q.tri[3 * g + 1], q.tri[3 * g + 2] });
        return true;
    }
    /// La tapa seguida más allá de su borde (con la altura del borde más cercano): por encima > 0, por debajo < 0.
    static double lado(const Tapa &t, const V3 &p, double zmin, double zmax) {
        const double z = dot(p - t.c, t.n); if (z > zmax) return z - zmax + 1e-6; if (z < zmin) return z - zmin - 1e-6;
        const P2 q{ dot(p - t.c, t.u), dot(p - t.c, t.w) }; double H;
        if (dentroPol(t.pol, q)) H = altura(t, q, t.f);
        else { double md = 1e300; H = 0; const size_t n = t.pol.size(); for (size_t i = 0; i < n; ++i) { const P2 &a = t.pol[i], &b = t.pol[(i + 1) % n]; const double d = distSeg(q, a, b); if (d < md) { md = d; const double dx = b.x - a.x, dy = b.y - a.y, L = dx * dx + dy * dy, w = L > 0 ? std::clamp(((q.x - a.x) * dx + (q.y - a.y) * dy) / L, 0., 1.) : 0; H = dot(t.v0[i] - t.c, t.n) * (1 - w) + dot(t.v0[(i + 1) % n] - t.c, t.n) * w; } } }
        return z - H;
    }
    /// Otra cáscara (un ojo, una lengua, el hueco de una pieza vaciada) por la que pasa la tapa `l`: se parte por donde la
    /// tapa la cruza (los puntos de altura cero de cada arista) y se cierra con su trozo de la misma tapa. Tampoco hay booleana.
    struct Parche { int lazo = 0, capa = 0; std::vector<Tri> f; std::vector<V3> v; std::vector<std::pair<int, int>> filo; };   // índice < 0: v[-1 - i]
    void cortaCapa(Salida &s, int l, int k, const Opciones &, std::vector<Parche> &out) {
        const Tapa &t = s.tapas[l]; double zmin = 1e300, zmax = -1e300; for (const V3 &p : t.v) { const double z = dot(p - t.c, t.n); zmin = std::min(zmin, z); zmax = std::max(zmax, z); }
        std::unordered_map<int, double> val; std::unordered_set<int> cero;
        auto f = [&](int x) { auto it = val.find(x); if (it != val.end()) return it->second; double d = lado(t, r.v[x], zmin, zmax); if (std::abs(d) < 1e-7) d = 1e-7; val[x] = d; return d; };
        const int n0 = r.caras(); std::vector<std::pair<int, int>> cortes;
        for (int i = 0; i < n0; ++i) if (capa[r.orig[i]] == k) for (int j = 0; j < 3; ++j) { const int h = 3 * i + j, a = r.tri[h], b = r.tri[Red::sig(h)]; if ((a < b || r.gem[h] < 0) && (f(a) > 0) != (f(b) > 0)) cortes.push_back({ a, b }); }
        for (auto &e : cortes) {
            const int h = r.arista(e.first, e.second, tmp); if (h < 0) continue;
            const V3 A = r.v[e.first], B = r.v[e.second]; double x = 0, y = 1; const bool sa = f(e.first) > 0;
            for (int q = 0; q < 34; ++q) { const double m = (x + y) / 2; ((lado(t, A + (B - A) * m, zmin, zmax) > 0) == sa ? x : y) = m; }
            const int m = r.parteArista(h, A + (B - A) * std::clamp(x, 1e-4, 1 - 1e-4)); cero.insert(m); val[m] = 0;
        }
        // El filo, recorrido con el lado + a la izquierda.
        std::unordered_map<int, std::vector<int>> sigue; Parche P; P.lazo = l; P.capa = k;
        for (int i = 0; i < r.caras(); ++i) if (capa[r.orig[i]] == k) for (int j = 0; j < 3; ++j) {
            const int h = 3 * i + j, a = r.tri[h], b = r.tri[Red::sig(h)], z = r.tri[Red::ant(h)]; if (!cero.count(a) || !cero.count(b) || cero.count(z)) continue;
            if (f(z) > 0) { sigue[a].push_back(b); P.filo.push_back({ a, b }); filo.insert(clave(a, b)); }
        }
        std::vector<std::vector<int>> an;
        while (!sigue.empty()) { std::vector<int> a; int x = sigue.begin()->first; while (true) { auto it = sigue.find(x); if (it == sigue.end()) break; a.push_back(x); const int y = it->second.back(); it->second.pop_back(); if (it->second.empty()) sigue.erase(it); x = y; } if (a.size() >= 3) an.push_back(a); }
        auto uv = [&](const V3 &p) { return P2{ dot(p - t.c, t.u), dot(p - t.c, t.w) }; };
        std::vector<std::vector<P2>> pl; double A = 0; for (auto &a : an) { pl.emplace_back(); for (int x : a) pl.back().push_back(uv(r.v[x])); A += areaPol(pl.back()); }
        const bool rev = A < 0; if (rev) for (size_t i = 0; i < an.size(); ++i) { std::reverse(an[i].begin(), an[i].end()); std::reverse(pl[i].begin(), pl[i].end()); }   // un hueco: del revés
        bool mal = an.empty();
        for (size_t i = 0; i < an.size(); ++i) if (areaPol(pl[i]) > 0) {
            std::vector<P2> Q = pl[i]; std::vector<int> id = an[i], ext(Q.size()); for (size_t j = 0; j < ext.size(); ++j) ext[j] = int(j);
            std::vector<std::vector<int>> hue; std::vector<const std::vector<P2> *> hp;
            for (size_t j = 0; j < an.size(); ++j) if (areaPol(pl[j]) <= 0 && dentroPol(pl[i], pl[j][0])) {
                bool mia = true; for (size_t q = 0; q < an.size() && mia; ++q) if (q != i && areaPol(pl[q]) > 0 && dentroPol(pl[q], pl[j][0]) && areaPol(pl[q]) < areaPol(pl[i])) mia = false; if (!mia) continue;
                std::vector<int> h; for (size_t q = 0; q < pl[j].size(); ++q) { h.push_back(int(Q.size())); Q.push_back(pl[j][q]); id.push_back(an[j][q]); } hue.push_back(h); hp.push_back(&pl[j]);
            }
            std::vector<Tri> F; if (!orejas(Q, ext, hue, F)) { mal = true; continue; }
            Red q; { std::vector<V3> v3; for (auto &p : Q) v3.push_back({ p.x, p.y, 0 }); q.haz(v3, F); std::fill(q.orig.begin(), q.orig.end(), 0); }
            { std::vector<int> c(q.tri.size()); for (size_t x = 0; x < c.size(); ++x) c[x] = int(x); ordena(q, c, {}, true); }
            std::vector<int> aqui(t.q0.size(), -1);
            for (size_t x = t.pol.size(); x < t.q0.size(); ++x) {   // los puntos de la membrana que caen dentro, para que siga su curva
                const P2 &p = t.q0[x]; if (!dentroPol(pl[i], p) || distPol(pl[i], p) < 0.05) continue; bool ok = true; for (auto *h : hp) if (dentroPol(*h, p) || distPol(*h, p) < 0.05) ok = false; if (!ok) continue;
                int g = -1; for (int y = 0; y < q.caras() && g < 0; ++y) { const V3 &a = q.v[q.tri[3 * y]], &b = q.v[q.tri[3 * y + 1]], &c = q.v[q.tri[3 * y + 2]]; if (area2({ a.x, a.y }, { b.x, b.y }, p) > 1e-9 && area2({ b.x, b.y }, { c.x, c.y }, p) > 1e-9 && area2({ c.x, c.y }, { a.x, a.y }, p) > 1e-9) g = y; } if (g < 0) continue;
                const size_t m0 = q.tri.size(); aqui[x] = q.parteCara(g, { p.x, p.y, 0 }); P.v.push_back(t.v0[x]); id.push_back(-int(P.v.size()));
                std::vector<int> c{ 3 * g, 3 * g + 1, 3 * g + 2 }; for (size_t y = m0; y < q.tri.size(); ++y) c.push_back(int(y)); ordena(q, c, {}, true);
            }
            for (auto &e : t.pie) if (aqui[e.first] >= 0 && aqui[e.second] >= 0) recupera(q, aqui[e.first], aqui[e.second]);
            for (int y = 0; y < q.caras(); ++y) { Tri z{ id[q.tri[3 * y]], id[q.tri[3 * y + 1]], id[q.tri[3 * y + 2]] }; if (rev) std::swap(z[1], z[2]); P.f.push_back(z); }
        }
        if (mal) { Aviso a; a.que = "one of the shells inside could not be closed after the cut"; a.lazo = l; a.grave = true; s.avisos.push_back(a); }
        out.push_back(std::move(P));
    }
    /// ¿La tapa va por dentro de la pieza? ¿Cruza la piel, otra cáscara u otra tapa? Con `para`, deja de mirar al pasar de esos mm.
    struct Fallos { double peor = 0; Aviso fuera, otra, tapa; std::unordered_set<int> capas; };
    Fallos asoma(const Tapa &t, const std::vector<const Arbol *> &otras, double para = 1e300) {
        Fallos z; const int na = int(t.fijos.size()), suya = t.capa; std::unordered_set<uint64_t> hechas;
        for (const Tri &f : t.f) for (int k = 0; k < 3; ++k) {
            const int a = f[k], b = f[(k + 1) % 3]; if (!hechas.insert(clave(a, b)).second) continue;
            if (a < na && b < na && filo.count(clave(t.fijos[a], t.fijos[b]))) continue;
            const V3 p = t.v[a], q = t.v[b], d = q - p, m = p + d * 0.5; const double L = len(d); if (L < 1e-6) continue;
            bool mal = false; auto fueraDe = [&](const V3 &p) { if (arbol.dentro(p, [&](int x) { return capa[x] == suya; })) return 0.; V3 y; double d2; arbol.cerca(p, y, d2, [&](int x) { return capa[x] == suya; }); return std::sqrt(d2); };
            double hondo = fueraDe(m); if (hondo > 1e-3) mal = true;   // a ras de una cara plana (una milésima): vale
            const double e0 = a < na ? std::min(0.3, 0.02 / L) : 0, e1 = b < na ? 1 - std::min(0.3, 0.02 / L) : 1;
            arbol.rayo(p, d, e0, e1, [&](int x, double w) { if (capa[x] == suya) { V3 y = p + d * w; double c = 1e300; if (a < na) c = std::min(c, len(y - p)); if (b < na) c = std::min(c, len(y - q)); if (c > 0.02) mal = true; } else { z.capas.insert(capa[x]); z.otra.donde.push_back(p + d * w); } return true; });
            if (mal) { if (hondo < 1e-3) for (double w : { 0.15, 0.3, 0.7, 0.85 }) hondo = std::max(hondo, fueraDe(p + d * w)); z.peor = std::max(z.peor, hondo); z.fuera.donde.push_back(m); }
            for (const Arbol *o : otras) o->rayo(p, d, 0, 1, [&](int, double w) { z.tapa.donde.push_back(p + d * w); return false; });
            if (z.peor > para || (para < 1e299 && !z.tapa.donde.empty())) return z;
        }
        if (!t.huecos.empty() && ncapas > 1) {   // por el hueco de la propia cáscara también pasa la tapa: lo que haya ahí se corta con ella
            hechas.clear(); for (const Tri &f : t.f0) for (int k = 0; k < 3; ++k) { const int a = f[k], b = f[(k + 1) % 3]; if (!hechas.insert(clave(a, b)).second) continue; const V3 p = t.v0[a], d = t.v0[b] - p; arbol.rayo(p, d, 0.01, 0.99, [&](int x, double w) { if (capa[x] != suya && z.capas.insert(capa[x]).second) z.otra.donde.push_back(p + d * w); return true; }); }
        }
        return z;
    }
    /// Lo que puede asomar una tapa sin que sea un fallo: en un pliegue (la punta de un mechón) unas décimas no se ven. Con base plana
    /// algo más, porque la pared entra de golpe y porque lo que se gana al imprimir lo vale.
    static double roza(const Tapa &t, size_t cuantas) { return !t.plana ? 0.3 : 50 * cuantas < 3 * t.f.size() / 2 ? 1.2 : 0.5; }   // un solo pliegue (menos del 2 % de las aristas) no tumba una base buena
    void revisa(Salida &s, const std::vector<char> &) {
        std::vector<Arbol> at(s.tapas.size()); for (size_t i = 0; i < s.tapas.size(); ++i) at[i].haz(s.tapas[i].v, s.tapas[i].f);
        for (size_t l = 0; l < s.tapas.size(); ++l) {
            std::vector<const Arbol *> otras; for (size_t j = 0; j < at.size(); ++j) if (j != l) otras.push_back(&at[j]);
            Fallos z = asoma(s.tapas[l], otras);
            if (!z.fuera.donde.empty() && z.peor > 0.15) {   // menos no se ve ni se imprime: no se dice
                z.fuera.grave = z.peor > roza(s.tapas[l], z.fuera.donde.size()); char b[96]; std::snprintf(b, sizeof b, z.fuera.grave ? "the cap comes out of the part, up to %.1f mm" : "the cap brushes the skin near the edge (%.2f mm)", z.peor); z.fuera.que = b; z.fuera.lazo = int(l); s.avisos.push_back(z.fuera); }
            if (!z.tapa.donde.empty()) { z.tapa.que = "this cap crosses another cap"; z.tapa.lazo = int(l); z.tapa.grave = true; s.avisos.push_back(z.tapa); }
            s.tapas[l].cruza.assign(z.capas.begin(), z.capas.end()); std::sort(s.tapas[l].cruza.begin(), s.tapas[l].cruza.end());
            if (!z.capas.empty()) { z.otra.que = std::to_string(z.capas.size()) + (z.capas.size() == 1 ? " other shell is" : " other shells are") + " cut by this cap too"; z.otra.lazo = int(l); s.avisos.push_back(z.otra); }
        }
    }

    // ── base plana ──
    /// Los dos ejes con los que se inclina una salida: hacia un lado (horizontal) y hacia arriba.
    static void ejes(const V3 &N, V3 &u, V3 &w) { u = unit(std::abs(N.z) < 0.97 ? cross({ 0, 0, 1 }, N) : cross({ 0, 1, 0 }, N)); w = cross(N, u); }
    struct Cand { V3 N; double hondo = 0, pared = 45, nota = 1e300; double q[7] = {}; };
    /// La tapa `l` con base plana, a mano o buscándola. Si no puede ser, se queda la tensa y se dice.
    void basePlana(Salida &s, std::vector<Tapa> &prov, size_t l, const Lazo &z, const std::vector<Conector> &cons, const Opciones &op, const std::vector<int> &zona) {
        const Tapa tensa = prov[l]; std::vector<V3> a; for (int x : tensa.anillo) a.push_back(r.v[x]);
        const V3 N0 = tensa.n * tensa.sg; V3 u0, w0; ejes(N0, u0, w0);
        auto intenta = [&](const V3 &N, double hondo, double pared, double suave = 0) {
            Tapa t = tensa; if (!plano(a, N * tensa.sg, t)) return false;
            t.plana = true; t.hondo = hondo; t.pared = pared; t.suave = suave; if (!hazTapa(t, 0, op.malla)) return false;
            const double c = std::max(1e-6, dot(N, N0)); t.sube = std::atan(dot(N, w0) / c) * 180 / PI_; t.lado = std::atan(dot(N, u0) / c) * 180 / PI_; for (double *g : { &t.sube, &t.lado }) if (std::abs(*g) < 0.05) *g = 0;   // nada de «-0°»
            prov[l] = std::move(t); return true; };
        auto avisa = [&](const std::string &q) { Aviso v; v.que = q; v.lazo = int(l); s.avisos.push_back(v); prov[l] = tensa; };
        if (z.forma == 1) {   // a mano: si la curva se cruza vista desde ahí, se inclina menos
            for (double q : { 1., 0.85, 0.7, 0.55, 0.4, 0.2, 0. }) { const auto tg = [&](double g) { return std::tan(std::clamp(g * q, -70., 70.) * PI_ / 180); };
                if (intenta(unit(N0 + w0 * tg(z.sube) + u0 * tg(z.lado)), std::max(0., z.hondo), z.pared)) { if (asoma(prov[l], {}, 0.5).peor > 0.5) { const Tapa seca = prov[l]; const V3 N = unit(N0 + w0 * tg(z.sube) + u0 * tg(z.lado)); if (!intenta(N, std::max(0., z.hondo), z.pared, 2) || asoma(prov[l], {}, 0.5).peor > 0.5) prov[l] = seca; } if (q < 1) { Aviso v; v.que = "tilted less than asked: from there the curve folds over itself"; v.lazo = int(l); s.avisos.push_back(v); } return; } }
            avisa("no flat base on this curve: the plain cap is used"); return;
        }
        double hace = 3; for (const Conector &k : cons) if (k.lazo == int(l)) hace = std::max(hace, k.alto + k.holgura + op.pared + 0.6 + (k.clic ? Clip(k).techo() : k.radio - 0.4 + (k.iman ? 0.1 : 0)));
        std::vector<Arbol> ot(prov.size()); std::vector<const Arbol *> otras; for (size_t j = 0; j < prov.size(); ++j) if (j != l) { const Tapa &q = j < s.tapas.size() ? s.tapas[j] : prov[j]; ot[j].haz(q.v, q.f); otras.push_back(&ot[j]); }
        const auto C = busca(tensa, a, zona, hace, op.pared); int van = 0; double menos = 1.2; Tapa casi;
        for (const Cand &c : C) {
            if (++van > 7) break;
            for (double suave : { 0., 1.5, 3. }) {
                if (!intenta(c.N, c.hondo, c.pared, suave)) break;
                const Fallos f = asoma(prov[l], otras, std::max(0.1, menos) + 1e-9); if (std::getenv("CORTE_DEPURA")) std::fprintf(stderr, "  prueba %d: hondo %.1f pared %.0f suave %.1f asoma %.3f%s\n", van, c.hondo, c.pared, suave, f.peor, f.tapa.donde.empty() ? "" : " cruza otra tapa");
                if (!f.tapa.donde.empty()) break; prov[l].automatica = true; if (f.peor <= 0.1) return;
                if (const double p = f.peor <= roza(prov[l], f.fuera.donde.size()) ? f.peor : 1e9; p < menos) { menos = p; casi = prov[l]; }   // roza la piel: solo si no hay otra
            }
            if (casi.plana && van > 2) break;
        }
        if (casi.plana) { prov[l] = casi; return; }
        avisa("no good flat base here: the plain cap is used");
    }
    /// Busca la base plana: 41 direcciones de salida, tres paredes y varias profundidades. Lo que mide, con la pieza
    /// tumbada sobre la base: el volumen de soporte que pediría, lo que apoya, si se vence, si queda sitio para los conectores,
    /// el techo que le deja a la otra pieza y si algo la engancha al salir.
    std::vector<Cand> busca(const Tapa &t0, const std::vector<V3> &a, const std::vector<int> &zona, double hace, double pared) {
        const int suya = t0.capa, zp = t0.sg > 0 ? t0.izq : t0.der, zb = t0.sg > 0 ? t0.der : t0.izq; const V3 N0 = t0.n * t0.sg; std::vector<Cand> out;
        struct Cara { V3 c, n; double a; }; std::vector<Cara> piel; std::vector<V3> pp, pb; std::vector<double> ap; V3 cm{}; double am = 0;
        std::vector<int> de(base.f.size(), -1); size_t np = 0, nb = 0;
        for (int f = 0; f < r.caras(); ++f) { np += zona[f] == zp; nb += zona[f] == zb; if (f < int(base.f.size()) && !hijas.count(f)) de[f] = zona[f]; }
        const size_t sp = std::max<size_t>(1, np / 9000), qp = std::max<size_t>(1, np / 260), qb = std::max<size_t>(1, nb / 520); size_t ip = 0, ib = 0;
        const double A0 = areaPol(t0.pol), L0 = std::sqrt(A0);
        auto lejos = [&](const V3 &p) { for (size_t i = 0; i < a.size(); i += 2) if (len(a[i] - p) < 0.8) return false; return true; };
        for (int f = 0; f < r.caras(); ++f) { bool P = zona[f] == zp, B = zona[f] == zb; const V3 c = (r.v[r.tri[3 * f]] + r.v[r.tri[3 * f + 1]] + r.v[r.tri[3 * f + 2]]) * (1. / 3);
            if (!P && !B) { if (capa[r.orig[f]] == suya || f % 4) continue; const P2 q{ dot(c - t0.c, t0.u), dot(c - t0.c, t0.w) }; if (!dentroPol(t0.pol, q)) continue; P = t0.sg * (dot(c - t0.c, t0.n) - altura(t0, q)) > 0; if (!P) continue; }   // otra cáscara que se irá con ella
            if (P) { if (ip % sp == 0) { const V3 n = r.normal(f); const double A = len(n) / 2; if (A > 1e-12) { piel.push_back({ c, n * (0.5 / A), A * double(sp) }); cm = cm + c * A; am += A; } } if (ip % qp == 0 && lejos(c)) pp.push_back(c); ++ip; }
            else { if (ib % qb == 0 && lejos(c)) pb.push_back(c); ++ib; } }
        if (piel.empty() || A0 < 4) return out; cm = cm * (1 / std::max(1e-12, am));
        double At = 0; for (const Cara &q : piel) At += q.a; const double Dv = std::max(A0 * L0, 0.02 * std::pow(At, 1.5));   // con qué se compara el soporte: el corte, o la pieza si es mucho mayor
        std::vector<V3> D{ N0 }; { V3 u, w; ejes(N0, u, w); for (double g : { 10., 20., 32., 45., 60. }) for (int i = 0; i < 8; ++i) { const double b = i * PI_ / 4, S = std::sin(g * PI_ / 180); D.push_back(unit(N0 * std::cos(g * PI_ / 180) + u * (S * std::cos(b)) + w * (S * std::sin(b)))); } }
        for (const V3 &N : D) {
            Tapa t = t0; if (!plano(a, N * t0.sg, t)) continue;
            const size_t na = a.size(); std::vector<double> za(na); double zm = 1e300, zM = -1e300; for (size_t i = 0; i < na; ++i) { za[i] = dot(a[i] - t.c, N); zm = std::min(zm, za[i]); zM = std::max(zM, za[i]); }
            const double A = areaPol(t.pol); if (A < 0.3 * A0) continue;
            // ¿Algo la engancha al salir por ahí?
            size_t tr = 0; auto choca = [&](const V3 &p, const V3 &d, int otro) { bool y = false; arbol.rayo(p, d, 0.2, 1e9, [&](int f, double) { const Tri &q = base.f[f]; if (de[f] == otro && dot(cross(base.v[q[1]] - base.v[q[0]], base.v[q[2]] - base.v[q[0]]), d) < 0) { y = true; return false; } return true; }); return y; };
            for (const V3 &p : pp) tr += choca(p, N, zb); for (const V3 &p : pb) tr += choca(p, N * -1, zp);
            const double trabado = double(tr) / double(std::max<size_t>(1, pp.size() + pb.size()));
            // Lo que cuelga y lo más bajo de la piel.
            double bajo = 1e300, va = 0, vh = 0; for (const Cara &q : piel) { const double z = dot(q.c - t.c, N), k = -dot(q.n, N); bajo = std::min(bajo, z); if (k > 0.72) { va += q.a * k; vh += q.a * k * z; } }
            // Muestras de la tapa: por cada una, los tramos macizos a lo largo de la salida.
            struct Mu { P2 p; double borde; std::vector<std::pair<double, double>> mac; }; std::vector<Mu> M; P2 lo{ 1e300, 1e300 }, hi{ -1e300, -1e300 }; for (auto &p : t.pol) { lo.x = std::min(lo.x, p.x); lo.y = std::min(lo.y, p.y); hi.x = std::max(hi.x, p.x); hi.y = std::max(hi.y, p.y); }
            const double h = std::sqrt(A / 200); bool hueca = false; size_t aire = 0;
            for (double y = lo.y + h / 2; y < hi.y; y += h) for (double x = lo.x + h / 2; x < hi.x; x += h) { const P2 p{ x, y }; if (!dentroPol(t.pol, p)) continue; Mu m; m.p = p; m.borde = distPol(t.pol, p); if (m.borde < 0.15 * h) continue;
                std::vector<std::pair<double, int>> cz; const V3 O = t.c + t.u * x + t.w * y; arbol.rayo(O, N, -1e6, 1e6, [&](int f, double w) { const Tri &q = base.f[f]; cz.push_back({ w, dot(cross(base.v[q[1]] - base.v[q[0]], base.v[q[2]] - base.v[q[0]]), N) < 0 ? 1 : -1 }); return true; });
                std::sort(cz.begin(), cz.end()); int w = 0; double e = 0; for (auto &c : cz) { const int v = w + c.second; if (w <= 0 && v > 0) e = c.first; if (w > 0 && v <= 0 && c.first - e > 1e-3) { if (!m.mac.empty() && e - m.mac.back().second < 0.05) m.mac.back().second = c.first; else m.mac.push_back({ e, c.first }); } w = v; }
                aire += m.mac.empty(); M.push_back(std::move(m)); }
            if (M.size() < 12) continue; hueca = 10 * aire > M.size(); if (hueca) continue;
            const double ce = A / double(M.size());
            for (double pa : { 45., 60., 75. }) {
                const double k = std::tan(pa * PI_ / 180); std::vector<double> w(M.size()); std::vector<P2> ha(M.size()); for (size_t i = 0; i < M.size(); ++i) w[i] = muro(t.pol, za, k, M[i].p, &ha[i]);
                for (double d : { 0., 0.6, 2., 4., 6., 8., 11., 14., 18., 23., 29., 36., 45., 56. }) {
                    if (d == 0 && zM - zm > 0.25) continue;   // al ras solo si la curva ya es plana
                    const double S = zm - d; double ap = 0, sitio = 0, techo = 0; size_t fuera = 0; V3 cb{};
                    for (size_t i = 0; i < M.size(); ++i) {
                        const double z = std::max(S, w[i]), mar = std::min(pared, 0.4 * M[i].borde); bool en = false; for (auto &q : M[i].mac) if (z - q.first >= mar && q.second - z >= mar) { en = true; if (w[i] < S && z - q.first >= hace && q.second - z >= hace) sitio += ce; break; } if (!en) ++fuera;
                        if (w[i] < S) { ap += ce; cb = cb + t.c + t.u * M[i].p.x + t.w * M[i].p.y; if (N.z < -0.72) techo += ce; }
                        else { const double L = std::hypot(ha[i].x, ha[i].y); const V3 g = L > 0 ? (t.u * ha[i].x + t.w * ha[i].y) * (1 / L) : V3{}; if (unit(N + g * k).z < -0.72) techo += ce; }
                    }
                    if (50 * fuera > M.size()) { if (d > 2) break; continue; }
                    if (ap < std::max(4., 0.08 * A)) continue;
                    cb = cb * (ce / ap); const double cama = std::min(S, bajo), R = std::sqrt(ap / PI_), alto = dot(cm - cb, N); const V3 dv = cm - cb - N * alto;
                    const double vuelo = std::max(0., vh - cama * va) + ap * std::max(0., S - bajo - 0.05);
                    const double vence = std::max(0., len(dv) / R - 0.6) + 0.25 * std::max(0., alto / R - 2), g = std::acos(std::clamp(dot(N, N0), -1., 1.)) / (PI_ / 4);
                    Cand q; q.N = N; q.hondo = d; q.pared = pa; q.nota = vuelo / Dv + 1.2 * techo / A0 + 0.8 * (1 - std::min(1., ap / (0.45 * A0))) + 0.5 * vence + 0.6 * (1 - std::min(1., sitio / (0.5 * ap))) + 0.25 * g * g + 0.15 * d / L0 + 6 * trabado + (trabado > 0.01 ? 0.5 : 0) + (pa > 70 ? 0.08 : 0);
                    if (std::getenv("CORTE_DEPURA")) { const double w[7] = { vuelo / Dv, techo / A0, ap, vence, sitio, trabado, g }; std::copy(w, w + 7, q.q); }
                    out.push_back(q);
                }
            }
        }
        std::sort(out.begin(), out.end(), [](const Cand &x, const Cand &y) { return x.nota < y.nota; });
        // Sin repetir casi lo mismo: si la primera no vale, la siguiente tiene que ser distinta de verdad.
        std::vector<Cand> u; for (const Cand &c : out) { bool ya = false; for (const Cand &o : u) ya |= dot(o.N, c.N) > 0.999 && std::abs(o.hondo - c.hondo) < 3 && o.pared == c.pared; if (!ya) u.push_back(c); if (u.size() >= 20) break; }
        if (std::getenv("CORTE_DEPURA")) for (size_t i = 0; i < u.size() && i < 5; ++i) std::fprintf(stderr, "base: nota %.3f hondo %.1f pared %.0f salida %.2f %.2f %.2f · soporte %.2f techo %.2f apoyo %.0f de %.0f vence %.2f sitio %.0f trabado %.3f\n", u[i].nota, u[i].hondo, u[i].pared, u[i].N.x, u[i].N.y, u[i].N.z, u[i].q[0], u[i].q[1], u[i].q[2], A0, u[i].q[3], u[i].q[4], u[i].q[5]);
        return u;
    }
    /// ¿Se pueden separar las dos piezas de una tapa por su dirección de salida? Rayos desde la piel de cada una contra la otra.
    void separa(Salida &s, int l, const std::vector<int> &pieza, const std::vector<Arbol> &ar) {
        const Tapa &t = s.tapas[l]; const int A = pieza[t.izq], B = pieza[t.der]; if (A < 0 || B < 0 || A == B) return;
        std::vector<V3> an; for (int x : t.anillo) an.push_back(r.v[x]); Aviso v; double mala = 0, toda = 1e300;
        for (int k = 0; k < 2; ++k) {
            const Pieza &P = s.piezas[k ? B : A], &Q = s.piezas[k ? A : B]; const Arbol &q = ar[k ? A : B]; const V3 d = t.n * (k ? -1 : 1); double T = 0, M = 0;
            const size_t paso = std::max<size_t>(1, P.m.f.size() / 1500);
            for (size_t f = 0; f < P.m.f.size(); f += paso) {
                if (P.orig[f] < 0) continue; const Tri &x = P.m.f[f]; const V3 c = (P.m.v[x[0]] + P.m.v[x[1]] + P.m.v[x[2]]) * (1. / 3); const double a = len(cross(P.m.v[x[1]] - P.m.v[x[0]], P.m.v[x[2]] - P.m.v[x[0]])) / 2; T += a;
                bool cerca = false; for (size_t i = 0; i < an.size() && !cerca; i += 2) cerca = len(an[i] - c) < 0.8; if (cerca) continue;
                bool toca = false; q.rayo(c, d, 0.2, 1e9, [&](int g, double) { const Tri &y = Q.m.f[g]; if (Q.orig[g] >= 0 && dot(cross(Q.m.v[y[1]] - Q.m.v[y[0]], Q.m.v[y[2]] - Q.m.v[y[0]]), d) < 0) { toca = true; return false; } return true; });
                if (toca) { M += a; v.donde.push_back(c); }
            }
            mala += M; toda = std::min(toda, T);
        }
        if (mala <= std::max(1.5, 0.006 * toda)) return;
        v.lazo = l; v.que = "the pieces catch each other when pulled apart: tilt the cut or move the curve"; s.avisos.push_back(v);
    }
    /// La pieza que se tumba sobre la base plana, si nada asoma por debajo de ella.
    void tumba(Salida &s, int l, const std::vector<int> &pieza) {
        const Tapa &t = s.tapas[l]; if (!t.plana || t.apoyo < 4) return; const int k = pieza[t.sg > 0 ? t.izq : t.der]; if (k < 0) return; Pieza &P = s.piezas[k]; const V3 N = t.n * t.sg;
        auto di = [&](const char *q) { Aviso v; v.que = q; v.lazo = l; s.avisos.push_back(v); };
        for (const Conector &c : t.con) if (c.tipo == 1 && !c.marca) { di("this piece cannot lie on its flat base: its pins stick out there"); return; }
        double b = 1e300; for (const V3 &p : P.m.v) b = std::min(b, dot(p - t.c, N)); if (b < t.sg * t.suelo - std::max(0.1, t.holgura)) { di("the flat base is not the lowest part of the piece: go deeper or tilt it"); return; }
        if (t.apoyo > P.apoyo) { P.tumba = true; P.abajo = N * -1; P.apoyo = t.apoyo; }
    }

    /// El contorno de la tapa con las huellas de sus conectores como agujeros.
    struct Contorno { std::vector<P2> Q; std::vector<int> ext; std::vector<std::vector<int>> hue; std::vector<std::vector<P2>> gr; };
    static Contorno contorno(const Tapa &t) {
        Contorno c; c.Q.assign(t.q.begin(), t.q.begin() + long(t.fijos.size())); c.hue = t.huecos; c.ext.resize(t.pol.size()); for (size_t i = 0; i < c.ext.size(); ++i) c.ext[i] = int(i);
        for (const Conector &k : t.con) { c.gr.push_back(boca(k)); std::vector<int> h; for (size_t i = c.gr.back().size(); i-- > 0;) h.push_back(int(c.Q.size() + i)); for (auto &p : c.gr.back()) c.Q.push_back(p); c.hue.push_back(h); }
        return c;
    }
    /// ¿Se puede construir la tapa con los conectores que lleva?
    static bool sale(const Tapa &t) {
        const Contorno co = contorno(t); if (t.plana) { Red q; std::vector<int> d, i; if (agujerea(t, co.gr, q, d, i)) return true; }
        std::vector<Tri> F; return orejas(co.Q, co.ext, co.hue, F);
    }
    /// Lo más metido de la boca en la pieza del lado `la` (tapa curva): desde ahí se cuenta el hondo de un imán, que es plano.
    static double fondoBoca(const Tapa &t, const std::vector<P2> &bo, int la) { double z = -1e300; for (const P2 &q : bo) z = std::max(z, la * altura(t, q, t.f)); return la * z; }
    /// Sitio y medidas de los conectores: dentro de la tapa (en el suelo, si la base es plana) y con pared alrededor en las dos piezas.
    void conectores(Salida &s, const std::vector<Conector> &cons, const Opciones &op) {
        // Los automáticos, de uno en uno; con 0, los que pida el tamaño de la base.
        std::vector<Conector> lista; std::vector<char> extra;
        for (const Conector &k : cons) {
            int n = 1; if (!k.puesto && k.automatico && k.lazo >= 0 && k.lazo < int(s.tapas.size())) { const Tapa &t = s.tapas[k.lazo]; const double A = t.plana && t.apoyo > 0 ? t.apoyo : areaPol(t.pol); n = k.cuantos > 0 ? k.cuantos : A < 160 ? 1 : A < 1200 ? 2 : A < 3500 ? 3 : 4; }
            for (int i = 0; i < std::min(n, 12); ++i) { lista.push_back(k); extra.push_back(k.cuantos == 0 && i > 0); }
        }
        auto prueba = [&](Tapa &t, const Conector &k, double pared) {   // lo que sobra de sitio en el peor punto; < 0: no cabe
            auto carne = [&](const V3 &p) { V3 q; double d; arbol.cerca(p, q, d); return arbol.dentro(p) && (ncapas == 1 || !arbol.dentro(p, [&](int x) { return capa[x] != t.capa; })) ? std::sqrt(d) : -std::sqrt(d); };
            if (!dentroPol(t.pol, k.uv)) return -1e9;
            const std::vector<P2> bo = boca(k); double m = 1e300, R = 0;
            for (const P2 &q : bo) { if (!dentroPol(t.pol, q)) return -1e8; m = std::min(m, distPol(t.pol, q) - pared); R = std::max(R, std::hypot(q.x - k.uv.x, q.y - k.uv.y)); }
            for (const auto &h : t.huecos) { std::vector<P2> H; for (int x : h) H.push_back(t.q[x]); if (dentroPol(H, k.uv)) return -1e8; for (const P2 &q : bo) { if (dentroPol(H, q)) return -1e8; m = std::min(m, distPol(H, q) - 0.5 * pared); } }   // ni en el aire de en medio (un vaso, entre dos patas)
            for (const Conector &o : t.con) { double Ro = 0; for (const P2 &q : boca(o)) Ro = std::max(Ro, std::hypot(q.x - o.uv.x, q.y - o.uv.y)); m = std::min(m, std::hypot(o.uv.x - k.uv.x, o.uv.y - k.uv.y) - R - Ro - 1.5 * pared); }
            if (m < 0) return m;
            const double zc = altura(t, k.uv, t.f); const V3 O = t.c + t.n * zc;
            if (t.plana) { if (std::abs(zc - t.suelo) > 1e-4) return -1e7; for (const P2 &q : bo) if (std::abs(altura(t, q, t.f) - t.suelo) > 1e-4) return -1e7; }
            const auto en = [&](const P2 &q, double z) { return O + t.u * q.x + t.w * q.y + t.n * z; };
            for (int la : { 1, -1 }) {   // por qué lado hay hueco
                if (k.tipo != 2 && la != (k.tipo == 0 ? t.sg : -t.sg)) continue;
                if (k.marca) { m = std::min(m, carne(en(k.uv, la * (k.alto + 0.6))) - 0.3); if (m < 0) return m; continue; }
                if (k.iman) { const auto h = huecoIman(k); const double z0 = fondoBoca(t, bo, la) - zc; if (!t.plana) { m = std::min(m, std::min(2., 0.7 * k.radio) - (fondoBoca(t, bo, 1) - fondoBoca(t, bo, -1))); if (m < 0) return m; }   // en una tapa curva, donde sea más plana: con más de un tercio de su diámetro entre medias un imán apenas tira
                    m = std::min(m, carne(en(k.uv, z0 + la * h[3].y)) - pared * 0.7); if (m < 0) return m;
                    for (int i = 0; i < 48; i += 6) { const double a = 2 * PI_ * i / 48; if (i == 0 && k.arriba >= 0) { m = std::min(m, carne(en({ k.uv.x + 1.42 * h[2].x * std::cos(k.arriba), k.uv.y + 1.42 * h[2].x * std::sin(k.arriba) }, z0 + la * h[2].y)) - pared * 0.6); if (m < 0) return m; }
                        for (double f : { 1., 0.5 }) { m = std::min(m, carne(en({ k.uv.x + h[2].x * std::cos(a), k.uv.y + h[2].x * std::sin(a) }, z0 + la * h[2].y * f)) - pared * 0.8); if (m < 0) return m; } }
                } else if (k.clic) { const Clip c(k); const auto h = c.hueco(); const auto &z = h[4]; m = std::min(m, carne(en(k.uv, la * h[5][2])) - pared * 0.7); if (m < 0) return m; const std::vector<P2> q = rect8(k, z[0], z[1], c.dentro());
                    for (int i : { 0, 1, 4, 5 }) for (double f : { 1., 0.6 }) { m = std::min(m, carne(en(q[i], la * z[2] * f)) - pared * 0.8); if (m < 0) return m; }
                } else { const double al = k.alto + k.holgura + pared;
                    m = std::min(m, carne(en(k.uv, la * al * 0.5)) - k.radio - pared * 0.8); m = std::min(m, carne(en(k.uv, la * (k.alto + k.holgura + (t.plana ? k.radio - 0.4 : 0)))) - pared * (t.plana ? 0.7 : 1));
                    for (int i = 0; i < 6 && m >= 0; ++i) { const double a = i * PI_ / 3; m = std::min(m, carne(en({ k.uv.x + k.radio * std::cos(a), k.uv.y + k.radio * std::sin(a) }, la * (k.alto + k.holgura))) - pared * 0.8); } }
            }
            return m; };
        auto mejorGiro = [&](Tapa &t, Conector &k, double pared) { if (!k.clic) return prueba(t, k, pared); double m = -1e300, g0 = k.giro, g = g0; for (double d : { 0., 90., 45., 135. }) { k.giro = g0 + d; const double v = prueba(t, k, pared); if (k.arriba >= 0 && m >= 0 && (d == 45 || d == 135)) break; if (v > m + (d > 0 && m >= 0 ? 0.4 : 0)) { m = v; g = k.giro; } if (m > 1.5) break; } k.giro = g; return m; };
        auto encoge = [&](Conector &k, const Conector &o, double e) { k.radio = std::max(o.radio * e, std::min(o.radio, k.clic ? 2.2 : 0.8)); k.alto = std::max(o.alto * e, std::min(o.alto, k.clic ? 6. : 2.)); k.ajuste = e; return !k.clic || Clip(k).cabe(); };
        // Donde puede ir un conector: el suelo de la base plana, o toda la tapa.
        auto sitios = [&](const Tapa &t, std::vector<P2> &C) {
            if (t.plana) { double x0 = 1e300, x1 = -1e300, y0 = 1e300, y1 = -1e300; for (const Tri &f : t.f0) { bool su = true; for (int a : f) su &= std::abs(dot(t.v0[a] - t.c, t.n) - t.suelo) < 1e-5; if (su) for (int a : f) { x0 = std::min(x0, t.q0[a].x); x1 = std::max(x1, t.q0[a].x); y0 = std::min(y0, t.q0[a].y); y1 = std::max(y1, t.q0[a].y); } }
                const double h = std::max(0.4, std::sqrt(std::max(0., (x1 - x0) * (y1 - y0)) / 320)); for (double y = y0 + h / 2; y < y1; y += h) for (double x = x0 + h / 2; x < x1; x += h) C.push_back({ x, y }); }
            else { const size_t salto = std::max<size_t>(1, (t.q.size() - t.fijos.size()) / 250); for (size_t i = t.fijos.size(); i < t.q.size(); i += salto) C.push_back(t.q[i]); }
        };
        // Automático: el sitio con más carne; si son varios, además lejos unos de otros.
        auto coloca = [&](Tapa &t, Conector &k, double pared, bool varios) {
            double mejor = -1e300; P2 mp{}; double mg = k.giro; const double L0 = std::sqrt(std::max(1., areaPol(t.pol))), g0 = k.giro; std::vector<P2> C;
            sitios(t, C);
            for (const P2 &p : C) { k.uv = p; k.giro = g0; double m = mejorGiro(t, k, pared); if (m < 0) continue;
                double v = m; if (varios) { double d = 1e300; for (const Conector &o : t.con) d = std::min(d, std::hypot(o.uv.x - p.x, o.uv.y - p.y)); v = std::min(m, 1.5) + (d < 1e299 ? 4 * d / L0 : 0); }
                if (v > mejor) { mejor = v; mp = p; mg = k.giro; } }
            k.uv = mp; k.giro = mg; return mejor > -1e299; };
        auto apunta = [&](Puesto &pu, const Tapa &t, const Conector &k) { pu.vale = true; pu.radio = k.radio; pu.alto = k.alto; pu.p = t.c + t.u * k.uv.x + t.w * k.uv.y + t.n * altura(t, k.uv, t.f); pu.flexion = k.clic ? Clip(k).flexion : 0; };
        struct Hecho { size_t i; int lazo, k; double pared; bool varios; }; std::vector<Hecho> autos; bool liso = false;
        for (size_t i = 0; i < lista.size(); ++i) {
            Conector k = lista[i]; if (k.lazo >= 0 && k.lazo < int(s.tapas.size())) { k.arriba = cielo(s.tapas[k.lazo]); if (k.clic && k.arriba >= 0) k.giro = k.arriba * 180 / PI_ + 45; }   // el clip en diagonal: su hueco, de lado, tiene los dos techos a 45° y no pide soporte
            if (k.iman && !k.puesto && k.automatico) {   // imanes: todos los de un corte del mismo tamaño, y de uno que se venda
                size_t n = 1; while (i + n < lista.size() && lista[i + n].iman && !lista[i + n].puesto && lista[i + n].lazo == k.lazo) ++n; i += n - 1;
                if (k.lazo < 0 || k.lazo >= int(s.tapas.size())) continue; Tapa &t = s.tapas[k.lazo]; k.junta = t.holgura / 2; const std::vector<Conector> ya = t.con; const size_t p0 = s.puestos.size(); const bool pedidos = k.cuantos > 1; bool hecho = false;
                const auto T = tallasIman(2 * k.radio, k.alto); std::vector<size_t> metas; for (size_t x : { pedidos ? n : std::min<size_t>(2, n), std::min<size_t>(2, n), size_t(1) }) if (metas.empty() || metas.back() != x) metas.push_back(x);
                for (size_t meta : metas) { for (const P2 &d : T) {
                    if (meta > 1 && d.x < 0.6 * T[0].x) continue; t.con = ya; Conector q = k; q.radio = d.x / 2; q.alto = d.y; size_t van = 0;
                    while (van < n) { Conector w = q; if (!coloca(t, w, op.pared, n > 1)) break; t.con.push_back(w); if (!sale(t)) { t.con.pop_back(); break; } ++van; }
                    if (van < meta) continue;
                    char b[120]; if (d.x < T[0].x || d.y < T[0].y) { std::snprintf(b, sizeof b, "a smaller magnet fits here: %g x %g mm", d.x, d.y); Aviso a; a.que = b; a.lazo = k.lazo; s.avisos.push_back(a); }
                    if (pedidos && van < n) { std::snprintf(b, sizeof b, van == 1 ? "room for %d magnet only" : "room for %d magnets only", int(van)); Aviso a; a.que = b; a.lazo = k.lazo; s.avisos.push_back(a); }
                    for (size_t v = 0; v < van; ++v) { const size_t c = ya.size() + v; s.puestos.push_back({ k.lazo, {}, t.n, 0, 0, false }); apunta(s.puestos.back(), t, t.con[c]); autos.push_back({ p0 + v, k.lazo, int(c), op.pared, van > 1 }); }
                    hecho = true; break; } if (hecho) break; }
                if (!hecho) { t.con = ya; Aviso a; a.que = "no room for a magnet here"; a.lazo = k.lazo; s.avisos.push_back(a); s.puestos.push_back({ k.lazo, {}, t.n, k.radio, k.alto, false }); }
                continue;
            }
            s.puestos.push_back({ k.lazo, k.sitio, {}, k.radio, k.alto, false }); Puesto &pu = s.puestos.back();
            if (k.lazo < 0 || k.lazo >= int(s.tapas.size())) continue;
            Tapa &t = s.tapas[k.lazo]; double pared = op.pared; pu.n = t.n; k.junta = t.holgura / (k.tipo == 2 ? 2 : 1); const Conector o = k; bool ok = false;
            auto dice = [&](const char *q, bool grave) { Aviso a; a.que = q; a.lazo = k.lazo; a.grave = grave; if (grave) a.donde.push_back(pu.p); s.avisos.push_back(a); };
            if (k.puesto) {   // a mano: en su sitio, más pequeño si hace falta
                k.uv = { dot(k.sitio - t.c, t.u), dot(k.sitio - t.c, t.w) }; pu.p = t.c + t.u * k.uv.x + t.w * k.uv.y + t.n * altura(t, k.uv, t.f);
                if (k.iman) {   // en su sitio con su tamaño; si no, el sitio más cercano; y si no, un imán menor
                    pared = std::min(op.pared, 0.6); std::vector<P2> C; sitios(t, C); const P2 u0 = k.uv; const auto di = [&](const P2 &p) { return std::hypot(p.x - u0.x, p.y - u0.y); }; std::sort(C.begin(), C.end(), [&](const P2 &x, const P2 &y) { return di(x) < di(y); }); C.insert(C.begin(), u0);
                    for (const P2 &d : tallasIman(2 * o.radio, o.alto)) { k.radio = d.x / 2; k.alto = d.y; for (const P2 &p : C) { if (di(p) > 2 * o.radio + 8) break; k.uv = p; if (prueba(t, k, pared) >= 0) { ok = true; break; } } if (ok) { if (d.x < 2 * o.radio - 1e-9 || d.y < o.alto - 1e-9) { char b[120]; std::snprintf(b, sizeof b, "a smaller magnet fits here: %g x %g mm", d.x, d.y); dice(b, false); } break; } }
                    if (!ok) { k = o; k.uv = u0; }
                } else for (double e : { 1., 0.85, 0.7, 0.55, 0.4, 0.3 }) { pared = std::min(op.pared, 0.6); if (encoge(k, o, e) && mejorGiro(t, k, pared) >= 0) { ok = true; break; } }
                if (!ok && !k.iman) {   // no cabe ahí (la pared, el borde): el sitio más cercano en el que sí
                    std::vector<P2> C; sitios(t, C); const P2 u0 = k.uv; const auto di = [&](const P2 &p) { return std::hypot(p.x - u0.x, p.y - u0.y); }; std::sort(C.begin(), C.end(), [&](const P2 &x, const P2 &y) { return di(x) < di(y); });
                    for (double e : { 1., 0.85, 0.7 }) { if (!encoge(k, o, e)) continue; for (const P2 &p : C) { if (di(p) > 2 * o.radio + 8) break; k.uv = p; k.giro = o.giro; if (mejorGiro(t, k, pared) >= 0) { ok = true; break; } } if (ok) break; }
                    if (!ok) k.uv = u0;
                }
                if (!ok) { dice(k.iman ? "a magnet does not fit where you put it: move it further in, or use a smaller one" : k.clic ? "a click connector does not fit where you put it: move it further in, or make it smaller" : "a connector does not fit where you put it: move it further in", true); continue; }
            } else if (k.automatico) {
                const bool varios = k.cuantos != 1 || (i + 1 < lista.size() && lista[i + 1].lazo == k.lazo) || (i > 0 && lista[i - 1].lazo == k.lazo);
                for (int v = 0; v < 2 && !ok; ++v) {
                    for (double e : { 1., 0.8, 0.65, 0.5, 0.4, 0.3 }) { if (extra[i] && e < 0.8) break; pared = e < 0.6 ? std::min(op.pared, 0.8) : op.pared; if (encoge(k, o, e) && coloca(t, k, pared, varios)) { ok = true; break; } }
                    if (ok || !o.clic || extra[i]) break;
                    if (!liso) dice("no room for a click connector: a plain one instead", false); liso = true; k = o; k.clic = false; k.lados = 24; k.radio = std::min(k.radio, 3.); k.alto = std::min(k.alto, 5.); lista[i] = k; const Conector p = k;   // cae a uno liso
                    for (double e : { 1., 0.8, 0.65, 0.5, 0.4, 0.3 }) { pared = e < 0.6 ? std::min(op.pared, 0.8) : op.pared; if (encoge(k, p, e) && coloca(t, k, pared, varios)) { ok = true; break; } }
                }
                if (!ok) { if (extra[i]) s.puestos.pop_back(); else dice("no room for a connector here", false); continue; }
                autos.push_back({ s.puestos.size() - 1, k.lazo, int(t.con.size()), pared, varios });
            } else if (prueba(t, k, pared) < 0) { pu.p = t.c + t.u * k.uv.x + t.w * k.uv.y + t.n * altura(t, k.uv, t.f); dice("a connector does not fit there: move it or make it smaller", true); continue; }
            t.con.push_back(k); apunta(pu, t, k);
            if (!sale(t)) { t.con.pop_back(); if (!autos.empty() && autos.back().i == s.puestos.size() - 1) autos.pop_back(); pu.vale = false; dice("a connector could not be built there: move it a little", true); }
        }
        // Los automáticos de una misma tapa se separan: cada uno vuelve a buscar sitio con los demás ya puestos.
        for (int v = 0; v < 2; ++v) for (const Hecho &h : autos) if (h.varios && s.tapas[h.lazo].con.size() > 1) {
            Tapa &t = s.tapas[h.lazo]; const Conector k0 = t.con[h.k]; Conector k = k0; std::vector<Conector> todos = t.con; t.con.erase(t.con.begin() + h.k); const bool ok = coloca(t, k, h.pared, true); t.con = todos; if (!ok) continue;
            t.con[h.k] = k; if (!sale(t)) t.con[h.k] = k0; apunta(s.puestos[h.i], t, t.con[h.k]);
        }
        // Imanes: una guía si hay uno solo (redondo, deja girar la pieza) y el punto que dice en qué pieza va la marca hacia fuera.
        for (size_t l = 0; l < s.tapas.size(); ++l) {
            Tapa &t = s.tapas[l]; int ni = 0, i0 = -1; double lejos = 0; for (size_t i = 0; i < t.con.size(); ++i) if (t.con[i].iman) { ++ni; if (i0 < 0) i0 = int(i); const auto b = boca(t.con[i]); lejos = std::max(lejos, fondoBoca(t, b, 1) - fondoBoca(t, b, -1)); } if (!ni) continue;
            const auto di = [&](const std::string &q) { Aviso a; a.que = q; a.lazo = int(l); s.avisos.push_back(a); };
            if (lejos > 0.4) { char b[140]; std::snprintf(b, sizeof b, "the cut is curved: the magnets stay %.1f mm apart. Easy print or Flat base bring them together", lejos); di(b); }
            if (t.con.size() == 1) {
                bool ok = false; if (t.con[0].guia) for (double r : { 1.6, 1.3 }) { Conector g; g.lazo = int(l); g.tipo = 0; g.lados = 24; g.radio = r; g.alto = 3; g.holgura = 0.15; g.punta = 0.5; if (!coloca(t, g, std::min(op.pared, 0.8), true)) continue; t.con.push_back(g); if (sale(t)) { ok = true; break; } t.con.pop_back(); }
                if (!ok) di(t.con[0].guia ? "a single magnet and no room for a guide pin: the piece can turn" : "a single magnet: the piece can turn");
            }
            const Conector m = t.con[size_t(i0)]; const double R = huecoIman(m)[0].x;
            bool punto = false;
            for (double d : { 0.8, 1.6, 0.42 * R + 0.8, 0.42 * R + 2 }) { if (punto) break; bool &ok = punto; for (int a = 0; a < 16 && !ok; ++a) {
                Conector p; p.lazo = int(l); p.marca = true; p.tipo = 1; p.radio = 0.9; p.alto = 0.6; p.uv = { m.uv.x + (R + p.radio + d) * std::cos(a * PI_ / 8), m.uv.y + (R + p.radio + d) * std::sin(a * PI_ / 8) }; if (prueba(t, p, 0.4) < 0) continue;
                t.con.push_back(p); if (sale(t)) ok = true; else t.con.pop_back(); } }
            if (!punto) di("no room for the dot that marks the poles: glue one side, then try the other against it before gluing");
        }
    }

    /// La base plana con las bocas de sus conectores, sin deshacer su malla (el pie de la pared se queda como está): se meten
    /// los puntos de cada boca, se recuperan sus lados y lo de dentro queda marcado (orig = -1). false: no salió.
    static bool agujerea(const Tapa &t, const std::vector<std::vector<P2>> &bocas, Red &q, std::vector<int> &de, std::vector<int> &ini) {
        { std::vector<V3> v; for (auto &p : t.q) v.push_back({ p.x, p.y, 0 }); q.haz(v, t.f); std::fill(q.orig.begin(), q.orig.end(), 0); } de.resize(t.q.size()); for (size_t i = 0; i < de.size(); ++i) de[i] = int(i);
        std::unordered_set<uint64_t> fijas; for (int h = 0; h < int(q.tri.size()); ++h) { const int g = q.gem[h]; if (g > h) { bool a = true, b = true; for (int k = 0; k < 3; ++k) { a &= std::abs(dot(t.v[q.tri[h / 3 * 3 + k]] - t.c, t.n) - t.suelo) < 1e-6; b &= std::abs(dot(t.v[q.tri[g / 3 * 3 + k]] - t.c, t.n) - t.suelo) < 1e-6; } if (a != b) fijas.insert(clave(q.tri[h], q.tri[Red::sig(h)])); } }
        for (const auto &B : bocas) {
            ini.push_back(int(q.v.size())); const int n = int(B.size()), i0 = ini.back();
            for (const P2 &p : B) {
                int f = -1, kk = 0; double mejor = -1e300; for (int x = 0; x < q.caras(); ++x) { double m = 1e300; int k0 = 0; for (int k = 0; k < 3; ++k) { const V3 &a = q.v[q.tri[3 * x + k]], &b = q.v[q.tri[3 * x + (k + 1) % 3]]; const double d = area2({ a.x, a.y }, { b.x, b.y }, p) / std::max(1e-300, len(b - a)); if (d < m) { m = d; k0 = k; } } if (m > mejor) { mejor = m; f = x; kk = k0; } if (m > 1e-6) break; }
                if (f < 0 || mejor < -1e-7) return false;
                for (int k = 0; k < 3; ++k) { const V3 &a = q.v[q.tri[3 * f + k]]; if (std::hypot(a.x - p.x, a.y - p.y) < 1e-6) return false; }
                if (mejor < 1e-6) { if (q.gem[3 * f + kk] < 0) return false; q.parteArista(3 * f + kk, { p.x, p.y, 0 }); } else q.parteCara(f, { p.x, p.y, 0 });
                de.push_back(-1);
            }
            for (int i = 0; i < n; ++i) { if (!recupera(q, i0 + i, i0 + (i + 1) % n)) return false; }
            for (int i = 0; i < n; ++i) fijas.insert(clave(i0 + i, i0 + (i + 1) % n));
        }
        std::vector<int> c(q.tri.size()), ab; for (size_t i = 0; i < c.size(); ++i) c[i] = int(i); ordena(q, c, fijas, true);
        for (size_t b = 0; b < bocas.size(); ++b) { const int n = int(bocas[b].size()); for (int i = 0; i < n; ++i) if (q.arista(ini[b] + i, ini[b] + (i + 1) % n, ab) < 0) return false; }
        for (int f = 0; f < q.caras(); ++f) { const V3 g = (q.v[q.tri[3 * f]] + q.v[q.tri[3 * f + 1]] + q.v[q.tri[3 * f + 2]]) * (1. / 3); for (const auto &B : bocas) if (dentroPol(B, { g.x, g.y })) { q.orig[f] = -1; break; } }
        for (int f = 0; f < q.caras(); ++f) if (q.orig[f] >= 0 && area2({ q.v[q.tri[3 * f]].x, q.v[q.tri[3 * f]].y }, { q.v[q.tri[3 * f + 1]].x, q.v[q.tri[3 * f + 1]].y }, { q.v[q.tri[3 * f + 2]].x, q.v[q.tri[3 * f + 2]].y }) <= 0) return false;
        return true;
    }

    /// La tapa de una pieza, con sus conectores: `mas` = la pieza está en el lado +n.
    void tapaDe(Salida &, const Tapa &t, bool mas, const std::vector<int> &va, Pieza &P, const Opciones &) {
        // Mismos triángulos para las dos piezas salvo dentro de la huella de cada conector.
        const size_t na = t.fijos.size(); std::vector<int> mv(t.v.size(), -1); for (size_t i = 0; i < na; ++i) mv[i] = va[i];
        const double g = t.retira(mas);
        auto pon = [&](const V3 &p) { P.m.v.push_back(p); return int(P.m.v.size()) - 1; };
        auto cara = [&](int a, int b, int c) { if (mas) std::swap(b, c); P.m.f.push_back({ a, b, c }); P.orig.push_back(-1 - t.capa); };   // las dadas miran a +n: cierran la pieza de -n
        if (t.con.empty()) {
            for (size_t i = na; i < t.v.size(); ++i) mv[i] = pon(t.v[i] + t.n * t.retira(mas, i));
            for (const Tri &f : t.f) cara(mv[f[0]], mv[f[1]], mv[f[2]]);
            return;
        }
        // Con conectores: contorno + huellas grandes como agujeros, y los puntos interiores de la membrana que queden fuera.
        const Contorno co = contorno(t); const auto &Q = co.Q; const auto &gr = co.gr;
        std::vector<Tri> F; std::vector<int> de; Red q; std::vector<int> bo0;   // bo0: dónde empieza la boca de cada conector
        const bool rejilla = t.plana && agujerea(t, gr, q, de, bo0);
        if (!rejilla) { q = Red(); de.clear(); bo0.clear(); size_t b = na; for (auto &h : gr) { bo0.push_back(int(b)); b += h.size(); } orejas(co.Q, co.ext, co.hue, F); }   // ya probado al aceptar el conector
        if (!rejilla) { std::vector<V3> v3; for (auto &p : Q) v3.push_back({ p.x, p.y, 0 }); q.haz(v3, F); std::fill(q.orig.begin(), q.orig.end(), 0); }
        { std::vector<int> c(q.tri.size()); for (size_t i = 0; i < c.size(); ++i) c[i] = int(i); ordena(q, c, {}, true); }
        double lado = 1e300; for (size_t i = na; i + 1 < t.q.size(); ++i) lado = std::min(lado, std::hypot(t.q[i].x - t.q[i + 1].x, t.q[i].y - t.q[i + 1].y));
        if (!rejilla) { de.assign(Q.size(), -1); for (size_t i = 0; i < na; ++i) de[i] = int(i); }
        if (!rejilla) for (size_t i = na; i < t.q.size(); ++i) {
            bool fuera = true; for (auto &h : gr) if (dentroPol(h, t.q[i]) || distPol(h, t.q[i]) < 0.3 * std::min(lado, 1e3)) { fuera = false; break; } if (!fuera) continue;
            int f = -1; for (int x = 0; x < q.caras() && f < 0; ++x) { const V3 &a = q.v[q.tri[3 * x]], &b = q.v[q.tri[3 * x + 1]], &c = q.v[q.tri[3 * x + 2]]; if (area2({ a.x, a.y }, { b.x, b.y }, t.q[i]) > 1e-9 && area2({ b.x, b.y }, { c.x, c.y }, t.q[i]) > 1e-9 && area2({ c.x, c.y }, { a.x, a.y }, t.q[i]) > 1e-9) f = x; }
            if (f < 0) continue;
            const size_t n0 = q.tri.size(); q.parteCara(f, { t.q[i].x, t.q[i].y, 0 }); de.push_back(int(i));
            std::vector<int> c{ 3 * f, 3 * f + 1, 3 * f + 2 }; for (size_t x = n0; x < q.tri.size(); ++x) c.push_back(int(x)); ordena(q, c, {}, true);
        }
        auto en3 = [&](const P2 &p, double z) { return t.c + t.u * p.x + t.w * p.y + t.n * z; };
        std::vector<int> id(q.v.size()); std::vector<double> alt(q.v.size(), 0);
        std::vector<char> vive(q.v.size(), 0); for (int f = 0; f < q.caras(); ++f) if (q.orig[f] >= 0) for (int k = 0; k < 3; ++k) vive[q.tri[3 * f + k]] = 1;
        for (size_t i = 0; i < q.v.size(); ++i) {
            if (i < na) { id[i] = va[i]; continue; } if (!vive[i]) continue;
            if (de[i] >= 0) { id[i] = pon(t.v[de[i]] + t.n * t.retira(mas, size_t(de[i]))); continue; }
            alt[i] = altura(t, { q.v[i].x, q.v[i].y }, t.f) + g; id[i] = pon(en3({ q.v[i].x, q.v[i].y }, alt[i]));
        }
        for (int f = 0; f < q.caras(); ++f) if (q.orig[f] >= 0) cara(id[q.tri[3 * f]], id[q.tri[3 * f + 1]], id[q.tri[3 * f + 2]]);
        for (size_t c = 0; c < t.con.size(); ++c) {
            const Conector &k = t.con[c]; const int n = int(gr[c].size()); std::vector<int> bor(n); for (int i = 0; i < n; ++i) bor[i] = id[bo0[c] + i];
            const double zc = altura(t, k.uv, t.f);
            // Tipo 0: el pivote sale de la pieza que se queda y entra en la otra (la de +n si sg > 0). Tipo 1: al revés. Tipo 2: hueco en las dos.
            const bool pivote = k.tipo != 2 && (k.tipo == 0 ? mas != (t.sg > 0) : mas == (t.sg > 0));
            const double haciaDentro = mas ? 1 : -1;
            const double haciaDonde = pivote ? (mas ? -1 : 1) : (mas ? 1 : -1);     // el hueco entra en la propia pieza
            auto anillo = [&](const std::vector<P2> &p, double z) { std::vector<int> a; for (auto &x : p) a.push_back(pon(en3(x, z))); return a; };
            auto banda = [&](const std::vector<int> &a, const std::vector<int> &b) { const int n = int(a.size()); for (int i = 0; i < n; ++i) { const int j = (i + 1) % n; cara(a[i], a[j], b[j]); cara(a[i], b[j], b[i]); } };
            auto tapa = [&](const std::vector<int> &a, double z) { const int m = pon(en3(k.uv, z)); for (int i = 0; i < n; ++i) cara(a[i], a[(i + 1) % n], m); };
            if (k.marca) {   // solo en la pieza que se queda; en la otra, la cara sigue
                if (mas == (t.sg > 0)) { tapa(bor, zc + g); continue; }
                const double z = zc + g + haciaDentro * k.alto; auto a = anillo(gr[c], z); banda(bor, a); tapa(a, z); continue;
            }
            if (k.iman) {
                const auto h = huecoIman(k); const double z0 = fondoBoca(t, gr[c], int(haciaDentro)) + g; std::vector<int> a = bor;
                const bool lado = k.arriba >= 0 && (!t.plana || mas != (t.sg > 0));   // la que se tumba lo lleva redondo: la gota se cierra enseguida, a 45°
                for (size_t i = 1; i < h.size(); ++i) { const double z = i == 1 && !lado && k.arriba >= 0 ? std::min(0.8 * k.alto, std::max(h[1].y, 0.42 * h[0].x)) : h[i].y; auto b = anillo(lado ? gota(k, h[i].x) : ronda0(k, h[i].x), z0 + haciaDentro * z); banda(a, b); a = b; } tapa(a, z0 + haciaDentro * h.back().y); continue;
            }
            const double ch = std::min({ k.punta, 0.4 * k.radio, 0.4 * k.alto });
            if (k.clic) {
                const Clip q(k); const double z0 = zc + g, xi = q.dentro();
                auto rec = [&](double x, double y, double z) { return anillo(rect8(k, x, y, xi), z0 + haciaDonde * z); };
                if (!pivote) { const auto h = q.hueco(); std::vector<int> a = bor; for (size_t i = 1; i < h.size(); ++i) { auto b = rec(h[i][0], h[i][1], h[i][2]); banda(a, b); a = b; } tapa(a, z0 + haciaDonde * h.back()[2]); }
                else {
                    std::vector<int> pie; for (auto &x : rect8(k, q.hx, q.hy, xi)) pie.push_back(pon(en3(x, altura(t, x, t.f) + g))); banda(bor, pie);
                    const std::vector<int> w = rec(q.hx, q.hy, q.zb); banda(pie, w); cara(w[7], w[2], w[3]); cara(w[7], w[3], w[6]);   // el alma, y el fondo de la ranura
                    for (int la : { 1, -1 }) {   // los dos brazos
                        auto cua = [&](double xo, double x, double z) { const auto r = rect8(k, xo, q.hy, x); const int id4[2][4] = { { 0, 1, 2, 7 }, { 4, 5, 6, 3 } }; std::vector<int> a; for (int i : id4[la < 0]) a.push_back(pon(en3(r[i], z0 + haciaDonde * z))); return a; };
                        std::vector<int> a = la > 0 ? std::vector<int>{ w[0], w[1], w[2], w[7] } : std::vector<int>{ w[4], w[5], w[6], w[3] }; const double x = q.hx - q.t;
                        if (q.f > 1e-3) { auto b = cua(q.hx, x, q.zb + q.f); banda(a, b); a = b; }
                        for (const P2 &p : q.fuera()) if (p.y > q.zb + q.f) { auto b = cua(p.x, x, p.y); banda(a, b); a = b; }
                        cara(a[0], a[1], a[2]); cara(a[0], a[2], a[3]);
                    }
                }
                continue;
            }
            if (pivote) {
                std::vector<P2> p = huella(k, 0), pp = huella(k, -ch); std::vector<int> pie;
                for (auto &x : p) pie.push_back(pon(en3(x, altura(t, x, t.f) + g)));
                banda(bor, pie);                                                   // la corona de la holgura
                const double z = zc + haciaDonde * k.alto; auto a = anillo(p, z - haciaDonde * ch), b = anillo(pp, z);
                banda(pie, a); banda(a, b); tapa(b, z);
            } else {
                const double z = zc + haciaDonde * (k.alto + k.holgura); auto a = anillo(gr[c], z); banda(bor, a);
                const double te = t.plana ? std::max(0., k.radio + k.holgura - 0.4) : 0;   // con base plana, el fondo en punta: tampoco pide soporte
                if (te > 0.1) { auto b = anillo(huella(k, k.holgura - te * std::cos(PI_ / k.lados)), z + haciaDonde * te); banda(a, b); tapa(b, z + haciaDonde * te); } else tapa(a, z);
            }
        }
    }
    void montaPieza(Salida &s, int p, const std::vector<int> &zona, const std::vector<int> &pieza, const Opciones &op) {
        Pieza &P = s.piezas[p]; std::unordered_map<int, int> mv;
        for (int f = 0; f < r.caras(); ++f) if (pieza[zona[f]] == p) {
            Tri t; for (int i = 0; i < 3; ++i) { const int x = r.tri[3 * f + i]; auto it = mv.find(x); if (it == mv.end()) { it = mv.emplace(x, int(P.m.v.size())).first; P.m.v.push_back(r.v[x]); } t[i] = it->second; }
            P.m.f.push_back(t); P.orig.push_back(r.orig[f]);
        }
        for (const Tapa &t : s.tapas) for (bool mas : { true, false }) if (pieza[mas ? t.izq : t.der] == p) {
            std::vector<int> va; for (int x : t.fijos) va.push_back(mv.at(x));
            tapaDe(s, t, mas, va, P, op);
            if (mas) for (const Conector &k : t.con) if (k.tipo == 2 && !k.iman) s.clavijas.push_back(k.clic ? clipSuelto(k) : clavija(k));
        }
    }
    /// Un clip como sólido: x = donde se doblan los brazos, y = grueso, z = la salida. `media`: solo de la junta para arriba.
    static Malla clipSolido(const Conector &k, bool media) {
        const Clip c(k); std::vector<P2> p, d = c.fuera(); const double x = c.hx - c.t, xi = c.dentro();
        for (auto &q : d) p.push_back(q); p.push_back({ x, c.L }); if (c.f > 1e-3) p.push_back({ x, c.zb + c.f }); p.push_back({ xi, c.zb });
        const size_t n = p.size(); for (size_t i = n; i-- > 0;) p.push_back({ -p[i].x, p[i].y });
        if (!media) { const size_t m = p.size(); for (size_t i = m - 1; i-- > 1;) p.push_back({ p[i].x, -p[i].y }); }   // la otra punta, sin repetir los dos de la junta
        Malla m; std::vector<int> e(p.size()); for (size_t i = 0; i < e.size(); ++i) e[i] = int(i); std::vector<Tri> F; orejas(p, e, {}, F); const int N = int(p.size());
        for (double y : { -c.hy, c.hy }) for (auto &q : p) m.v.push_back({ q.x, y, q.y });
        for (const Tri &f : F) { m.f.push_back({ f[0], f[1], f[2] }); m.f.push_back({ f[0] + N, f[2] + N, f[1] + N }); }
        for (int i = 0; i < N; ++i) { const int j = (i + 1) % N; m.f.push_back({ i, i + N, j + N }); m.f.push_back({ i, j + N, j }); }
        return m;
    }
    /// El clip suelto como se imprime: tumbado, con las capas a lo largo de los brazos.
    static Malla clipSuelto(const Conector &k) { Malla m = clipSolido(k, false); const double hy = Clip(k).hy; for (V3 &p : m.v) p = { p.x, -p.z, p.y + hy }; return m; }
    /// El conector en su sitio, para pintarlo antes de cortar.
    static Malla enSitio(const Tapa &t, const Conector &k) {
        const double la = k.tipo == 1 ? -t.sg : t.sg, z = altura(t, k.uv, t.f) + (k.tipo == 2 ? (t.retira(true) + t.retira(false)) / 2 : t.retira(la < 0)), G = k.giro * PI_ / 180; Malla m;
        if (k.iman || k.marca) { Conector q = k; q.uv = {}; const double H = k.marca ? 0.3 : k.alto + 0.1; const auto p = ronda(q, k.radio, k.marca ? 16 : 48); const int n = int(p.size()); for (double y : { -H, H }) for (auto &x : p) m.v.push_back({ x.x, x.y, y }); m.v.push_back({ 0, 0, -H }); m.v.push_back({ 0, 0, H }); for (int i = 0; i < n; ++i) { const int j = (i + 1) % n; m.f.push_back({ i, j, j + n }); m.f.push_back({ i, j + n, i + n }); m.f.push_back({ j, i, 2 * n }); m.f.push_back({ i + n, j + n, 2 * n + 1 }); } }
        else if (k.clic) { m = clipSolido(k, k.tipo != 2); const double C = std::cos(G), S = std::sin(G); if (k.tipo != 2 && la < 0) for (V3 &p : m.v) { p.z = -p.z; p.y = -p.y; } for (V3 &p : m.v) p = { p.x * C - p.y * S, p.x * S + p.y * C, p.z }; }
        else { m = clavija(k); for (V3 &p : m.v) p.z = k.tipo == 2 ? p.z - k.alto : p.z / 2; if (k.tipo != 2 && la < 0) for (V3 &p : m.v) { p.z = -p.z; } }
        for (V3 &p : m.v) p = t.c + t.u * (p.x + k.uv.x) + t.w * (p.y + k.uv.y) + t.n * (z + p.z); return m;
    }
    static Malla clavija(const Conector &k) {   // tumbada en el origen, de pie: alto total = dos veces k.alto
        Malla m; const double ch = std::min({ k.punta, 0.4 * k.radio, 0.4 * k.alto }), H = 2 * k.alto; Conector c = k; c.uv = {}; const int n = k.lados;
        const double zs[4] = { 0, ch, H - ch, H }, ex[4] = { -ch, 0, 0, -ch };
        for (int a = 0; a < 4; ++a) for (auto &p : huella(c, ex[a])) m.v.push_back({ p.x, p.y, zs[a] });
        for (int a = 0; a < 3; ++a) for (int i = 0; i < n; ++i) { const int j = (i + 1) % n; m.f.push_back({ a * n + i, a * n + j, (a + 1) * n + j }); m.f.push_back({ a * n + i, (a + 1) * n + j, (a + 1) * n + i }); }
        m.v.push_back({ 0, 0, 0 }); m.v.push_back({ 0, 0, H });
        for (int i = 0; i < n; ++i) { const int j = (i + 1) % n; m.f.push_back({ j, i, 4 * n }); m.f.push_back({ 3 * n + i, 3 * n + j, 4 * n + 1 }); }
        return m;
    }
};

// ───────── ayudas para dibujar y comprobar ─────────
/// El anillo que un plano (o, n) marca en la pieza al pasar por la cara `cara`: para «arrastra una línea y sale la vuelta entera».
inline std::vector<V3> anilloPlano(const Red &r, int cara, const V3 &o, const V3 &n) {
    auto s = [&](int x) { const double d = dot(r.v[x] - o, n); return d == 0 ? 1e-12 : d; };
    int h = -1; for (int k = 0; k < 3 && h < 0; ++k) { const int a = r.tri[3 * cara + k], b = r.tri[3 * cara + (k + 1) % 3]; if (s(a) > 0 && s(b) < 0) h = 3 * cara + k; }
    std::vector<V3> out; if (h < 0) return out; const int ini = h;
    for (size_t paso = 0; paso < r.tri.size(); ++paso) {
        const int a = r.tri[h], b = r.tri[Red::sig(h)]; const double x = s(a), y = s(b); out.push_back(r.v[a] + (r.v[b] - r.v[a]) * (x / (x - y)));
        // en esta cara, salir por la arista que va de negativo a positivo; en la vecina esa misma arista entra de positivo a negativo
        const int c = r.tri[Red::ant(h)]; const int e = s(c) > 0 ? Red::sig(h) : Red::ant(h); const int g = r.gem[e];
        if (g < 0) return {}; h = g; if (h == ini) return out;
    }
    return {};
}
/// La pieza apoyada con `abajo` hacia la cama: lo que toca, lo que pide soporte (más de 45°) y cuánto volumen de soporte sería.
inline Apoyo apoyo(const Malla &m, const V3 &abajo) {
    Apoyo r; double b = 1e300; for (const V3 &p : m.v) b = std::min(b, -dot(p, abajo));
    for (const Tri &t : m.f) { const V3 n = cross(m.v[t[1]] - m.v[t[0]], m.v[t[2]] - m.v[t[0]]); const double A = len(n) / 2, k = A > 1e-12 ? dot(n, abajo) / (2 * A) : 0; if (k < 0.72) continue;
        const double z = -dot(m.v[t[0]] + m.v[t[1]] + m.v[t[2]], abajo) / 3 - b; if (z < 0.05) { if (k > 0.99) r.base += A; } else if (z > 0.25) { r.voladizo += A * k; r.vuelo += A * k * z; } }
    return r;
}
/// Gira una pieza para que `abajo` mire a la cama y la deja en z = 0, con su centro en planta donde estaba.
inline void tumba(Malla &m, const V3 &abajo) {
    const V3 d = unit(abajo), e = std::abs(d.z) > 0.999 ? V3{ 1, 0, 0 } : unit(cross(d, { 0, 0, -1 })); const double C = -d.z, S = std::sqrt(std::max(0., 1 - C * C));   // giro más corto alrededor de e
    auto caja = [&](V3 &lo, V3 &hi) { lo = { 1e300, 1e300, 1e300 }; hi = lo * -1; for (auto &p : m.v) { lo = { std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z) }; hi = { std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z) }; } };
    V3 a, b, c, f; caja(a, b); for (V3 &p : m.v) p = p * C + cross(e, p) * S + e * (dot(e, p) * (1 - C)); caja(c, f);
    const V3 q{ (a.x + b.x - c.x - f.x) / 2, (a.y + b.y - c.y - f.y) / 2, -c.z }; for (V3 &p : m.v) p = p + q;
}
struct Medida { long abiertas = 0; double volumen = 0, area = 0; long degeneradas = 0; };
inline Medida mide(const Malla &m) {
    Medida r; std::unordered_map<uint64_t, int> e; e.reserve(m.f.size() * 3);
    for (const Tri &t : m.f) { for (int k = 0; k < 3; ++k) ++e[(uint64_t(uint32_t(t[k])) << 32) | uint32_t(t[(k + 1) % 3])]; const V3 n = cross(m.v[t[1]] - m.v[t[0]], m.v[t[2]] - m.v[t[0]]); r.area += len(n) / 2; r.degeneradas += len(n) < 1e-12; r.volumen += dot(m.v[t[0]] - m.v[0], n) / 6; }
    for (auto &kv : e) { auto it = e.find((kv.first << 32) | (kv.first >> 32)); const int o = it == e.end() ? 0 : it->second; if (kv.second > o) r.abiertas += kv.second - o; }
    return r;
}

} // namespace corte
