// Orca: NeoWipeTower for all non bbl printers, support all MMU device and toolchanger.
#include "NeoWipeTower.hpp"
#include "../NeoDebug.hpp"  // NEOTKO_NEODEBUG_CONSOLE_TAG s285 — log path + live channel switch
#include "../NeoTowerZ.hpp"  // NEOTKO_NEOTOWER_TAG — synthetic/same_plane thresholds (NOMINAL_LH_MIN)

#include <cassert>
#include <iostream>
#include <vector>
#include <numeric>
#include <memory>
#include <limits>
#include <sstream>
#include <iomanip>

#include "ClipperUtils.hpp"
#include "GCodeProcessor.hpp"
#include "BoundingBox.hpp"
#include "LocalesUtils.hpp"
#include "Geometry.hpp"
#include "PrintConfig.hpp"
#include "Surface.hpp"
#include "Fill/FillRectilinear.hpp"

#include <boost/algorithm/string/predicate.hpp>
#include <boost/log/trivial.hpp>

namespace Slic3r {

constexpr float         flat_iron_speed                = 10.f * 60.f;
static const double     wipe_tower_wall_infill_overlap = 0.0;
static constexpr double WIPE_TOWER_RESOLUTION          = 0.1;
static constexpr double WT_SIMPLIFY_TOLERANCE_SCALED   = 0.001f / SCALING_FACTOR_INTERNAL;
static constexpr int    arc_fit_size                   = 20;
static constexpr size_t LEGACY_NO_TOOL                 = static_cast<size_t>(std::numeric_limits<unsigned int>::max());
#define SCALED_WIPE_TOWER_RESOLUTION (WIPE_TOWER_RESOLUTION / SCALING_FACTOR_INTERNAL)
enum class LimitFlow { None, LimitPrintFlow, LimitRammingFlow };
static const std::map<float, float> nozzle_diameter_to_nozzle_change_width{{0.2f, 0.5f}, {0.4f, 1.0f}, {0.6f, 1.2f}, {0.8f, 1.4f}};

// NEOTKO_NEOWIPETOWER_TAG s205-5a.1 — these file-scope geometry helpers (and the
// Segment/IntersectionInfo/PointWithFlag structs below) are a verbatim copy of the
// ones in WipeTower2.cpp. They have external linkage there; keeping them external
// here too would produce duplicate-symbol link errors (and ODR UB for the structs).
// Wrapping the whole block in an anonymous namespace gives them internal linkage,
// isolating this TU from WipeTower2.cpp. Behavior unchanged (helpers are TU-local).
namespace {

inline bool is_no_tool_sentinel(size_t tool)
{
    return tool == LEGACY_NO_TOOL || tool == size_t(-1);
}

inline float align_round(float value, float base) { return std::round(value / base) * base; }

inline float align_ceil(float value, float base) { return std::ceil(value / base) * base; }

inline float align_floor(float value, float base) { return std::floor((value) / base) * base; }

static bool is_valid_gcode(const std::string& gcode)
{
    int  str_size    = gcode.size();
    int  start_index = 0;
    int  end_index   = 0;
    bool is_valid    = false;
    while (end_index < str_size) {
        if (gcode[end_index] != '\n') {
            end_index++;
            continue;
        }

        if (end_index > start_index) {
            std::string line_str = gcode.substr(start_index, end_index - start_index);
            line_str.erase(0, line_str.find_first_not_of(" "));
            line_str.erase(line_str.find_last_not_of(" ") + 1);
            if (!line_str.empty() && line_str[0] != ';') {
                is_valid = true;
                break;
            }
        }

        start_index = end_index + 1;
        end_index   = start_index;
    }

    return is_valid;
}

Polygon chamfer_polygon(Polygon& polygon, double chamfer_dis = 2., double angle_tol = 30. / 180. * PI)
{
    if (polygon.points.size() < 3)
        return polygon;
    Polygon res;
    res.points.reserve(polygon.points.size() * 2);
    int    mod           = polygon.points.size();
    double cos_angle_tol = abs(std::cos(angle_tol));

    for (int i = 0; i < polygon.points.size(); i++) {
        Vec2d  a      = unscaled(polygon.points[(i - 1 + mod) % mod]);
        Vec2d  b      = unscaled(polygon.points[i]);
        Vec2d  c      = unscaled(polygon.points[(i + 1) % mod]);
        double ab_len = (a - b).norm();
        double bc_len = (b - c).norm();
        Vec2d  ab     = (b - a) / ab_len;
        Vec2d  bc     = (c - b) / bc_len;
        assert(ab_len != 0);
        assert(bc_len != 0);
        float cosangle = ab.dot(bc);
        // std::cout << " angle " << acos(cosangle) << " cosangle " << cosangle << std::endl;
        // std::cout << " ab_len " << ab_len << " bc_len " << bc_len << std::endl;
        if (abs(cosangle) < cos_angle_tol) {
            float real_chamfer_dis = std::min({chamfer_dis, ab_len / 2.1, bc_len / 2.1}); // 2.1 to ensure the points do not coincide
            Vec2d left             = b - ab * real_chamfer_dis;
            Vec2d right            = b + bc * real_chamfer_dis;
            res.points.push_back(scaled(left));
            res.points.push_back(scaled(right));
        } else
            res.points.push_back(polygon.points[i]);
    }
    res.points.shrink_to_fit();
    return res;
}

Polygon neo_rounding_polygon(Polygon& polygon, double rounding = 2., double angle_tol = 30. / 180. * PI)
{
    if (polygon.points.size() < 3)
        return polygon;
    Polygon res;
    res.points.reserve(polygon.points.size() * 2);
    int    mod           = polygon.points.size();
    double cos_angle_tol = abs(std::cos(angle_tol));

    for (int i = 0; i < polygon.points.size(); i++) {
        Vec2d  a      = unscaled(polygon.points[(i - 1 + mod) % mod]);
        Vec2d  b      = unscaled(polygon.points[i]);
        Vec2d  c      = unscaled(polygon.points[(i + 1) % mod]);
        double ab_len = (a - b).norm();
        double bc_len = (b - c).norm();
        Vec2d  ab     = (b - a) / ab_len;
        Vec2d  bc     = (c - b) / bc_len;
        assert(ab_len != 0);
        assert(bc_len != 0);
        float cosangle = ab.dot(bc);
        cosangle       = std::clamp(cosangle, -1.f, 1.f);
        bool is_ccw    = cross2(ab, bc) > 0;
        if (abs(cosangle) < cos_angle_tol) {
            float real_rounding_dis = std::min({rounding, ab_len / 2.1, bc_len / 2.1}); // 2.1 to ensure the points do not coincide
            Vec2d left              = b - ab * real_rounding_dis;
            Vec2d right             = b + bc * real_rounding_dis;
            // Point r_left            = scaled(left);
            // Point r_right            = scaled(right);
            // std::cout << " r_left  " << r_left[0] << " " << r_left[1] << std::endl;
            // std::cout << " r_right  " << r_right[0] << " " << r_right[1] << std::endl;
            {
                float half_angle = std::acos(cosangle) / 2.f;
                // std::cout << " half_angle  " << cos(half_angle) << std::endl;

                Vec2d dir  = (right - left).normalized();
                dir        = Vec2d{-dir[1], dir[0]};
                dir        = is_ccw ? dir : -dir;
                double dis = real_rounding_dis / sin(half_angle);
                // std::cout << " dis  " << dis << std::endl;

                Vec2d      center = b + dir * dis;
                double     radius = (left - center).norm();
                ArcSegment arc(scaled(center), scaled(radius), scaled(left), scaled(right),
                               is_ccw ? ArcDirection::Arc_Dir_CCW : ArcDirection::Arc_Dir_CW);
                int        n = arc_fit_size;
                // std::cout << "start  " << arc.start_point[0] << " " << arc.start_point[1] << std::endl;
                // std::cout << "end  " << arc.end_point[0] << " " << arc.end_point[1] << std::endl;
                // std::cout << "start angle   " << arc.polar_start_theta << " end angle " << arc.polar_end_theta << std::endl;
                for (int j = 0; j < n; j++) {
                    float cur_angle = arc.polar_start_theta + (float) j / n * arc.angle_radians;
                    // std::cout << " cur_angle " << cur_angle << std::endl;
                    if (cur_angle > 2 * PI)
                        cur_angle -= 2 * PI;
                    else if (cur_angle < 0)
                        cur_angle += 2 * PI;
                    Point tmp = arc.center + Point{arc.radius * std::cos(cur_angle), arc.radius * std::sin(cur_angle)};
                    // std::cout << "j = " << j << std::endl;
                    // std::cout << "tmp  = " << tmp[0]<<" "<<tmp[1] << std::endl;
                    res.points.push_back(tmp);
                }
            }
            res.points.push_back(scaled(right));
        } else
            res.points.push_back(polygon.points[i]);
    }
    res.remove_duplicate_points();
    res.points.shrink_to_fit();
    return res;
}

Polygon rounding_rectangle(Polygon& polygon, double rounding = 2., double angle_tol = 30. / 180. * PI)
{
    if (polygon.points.size() < 3)
        return polygon;
    Polygon res;
    res.points.reserve(polygon.points.size() * 2);
    int    mod           = polygon.points.size();
    double cos_angle_tol = abs(std::cos(angle_tol));

    for (int i = 0; i < polygon.points.size(); i++) {
        Vec2d  a      = unscaled(polygon.points[(i - 1 + mod) % mod]);
        Vec2d  b      = unscaled(polygon.points[i]);
        Vec2d  c      = unscaled(polygon.points[(i + 1) % mod]);
        double ab_len = (a - b).norm();
        double bc_len = (b - c).norm();
        Vec2d  ab     = (b - a) / ab_len;
        Vec2d  bc     = (c - b) / bc_len;
        assert(ab_len != 0);
        assert(bc_len != 0);
        float cosangle = ab.dot(bc);
        cosangle       = std::clamp(cosangle, -1.f, 1.f);
        bool is_ccw    = cross2(ab, bc) > 0;
        if (abs(cosangle) < cos_angle_tol) {
            float real_rounding_dis = std::min({rounding, ab_len / 2.1, bc_len / 2.1}); // 2.1 to ensure the points do not coincide
            Vec2d left              = b - ab * real_rounding_dis;
            Vec2d right             = b + bc * real_rounding_dis;
            // Point r_left            = scaled(left);
            // Point r_right           = scaled(right);
            //  std::cout << " r_left  " << r_left[0] << " " << r_left[1] << std::endl;
            //  std::cout << " r_right  " << r_right[0] << " " << r_right[1] << std::endl;
            {
                Vec2d      center = b;
                double     radius = real_rounding_dis;
                ArcSegment arc(scaled(center), scaled(radius), scaled(left), scaled(right),
                               is_ccw ? ArcDirection::Arc_Dir_CCW : ArcDirection::Arc_Dir_CW);
                int        n = arc_fit_size;
                // std::cout << "start  " << arc.start_point[0] << " " << arc.start_point[1] << std::endl;
                // std::cout << "end  " << arc.end_point[0] << " " << arc.end_point[1] << std::endl;
                // std::cout << "start angle   " << arc.polar_start_theta << " end angle " << arc.polar_end_theta << std::endl;
                for (int j = 0; j < n; j++) {
                    float cur_angle = arc.polar_start_theta + (float) j / n * arc.angle_radians;
                    // std::cout << " cur_angle " << cur_angle << std::endl;
                    if (cur_angle > 2 * PI)
                        cur_angle -= 2 * PI;
                    else if (cur_angle < 0)
                        cur_angle += 2 * PI;
                    Point tmp = arc.center + Point{arc.radius * std::cos(cur_angle), arc.radius * std::sin(cur_angle)};
                    // std::cout << "j = " << j << std::endl;
                    // std::cout << "tmp  = " << tmp[0]<<" "<<tmp[1] << std::endl;
                    res.points.push_back(tmp);
                }
            }
            res.points.push_back(scaled(right));
        } else
            res.points.push_back(polygon.points[i]);
    }
    res.points.shrink_to_fit();
    return res;
}

std::pair<bool, Vec2f> ray_intersetion_line(const Vec2f& a, const Vec2f& v1, const Vec2f& b, const Vec2f& c)
{
    const Vec2f v2    = c - b;
    double      denom = cross2(v1, v2);
    if (fabs(denom) < EPSILON)
        return {false, Vec2f(0, 0)};
    const Vec2f v12    = (a - b);
    double      nume_a = cross2(v2, v12);
    double      nume_b = cross2(v1, v12);
    double      t1     = nume_a / denom;
    double      t2     = nume_b / denom;
    if (t1 >= 0 && t2 >= 0 && t2 <= 1.) {
        // Get the intersection point.
        Vec2f res = a + t1 * v1;
        return std::pair<bool, Vec2f>(true, res);
    }
    return std::pair<bool, Vec2f>(false, Vec2f{0, 0});
}
Polygon scale_polygon(const std::vector<Vec2f>& points)
{
    Polygon res;
    for (const auto& p : points)
        res.points.push_back(scaled(p));
    return res;
}
std::vector<Vec2f> unscale_polygon(const Polygon& polygon)
{
    std::vector<Vec2f> res;
    for (const auto& p : polygon.points)
        res.push_back(unscaled<float>(p));
    return res;
}

Polygon generate_rectange(const Line& line, coord_t offset)
{
    Point p1 = line.a;
    Point p2 = line.b;

    double dx = p2.x() - p1.x();
    double dy = p2.y() - p1.y();

    double length = std::sqrt(dx * dx + dy * dy);

    double ux = dx / length;
    double uy = dy / length;

    double vx = -uy;
    double vy = ux;

    double ox = vx * offset;
    double oy = vy * offset;

    Points rect;
    rect.resize(4);
    rect[0] = {p1.x() + ox, p1.y() + oy};
    rect[1] = {p1.x() - ox, p1.y() - oy};
    rect[2] = {p2.x() - ox, p2.y() - oy};
    rect[3] = {p2.x() + ox, p2.y() + oy};
    Polygon poly(rect);
    return poly;
};

struct Segment
{
    Vec2f      start;
    Vec2f      end;
    bool       is_arc = false;
    ArcSegment arcsegment;
    Segment(const Vec2f& s, const Vec2f& e) : start(s), end(e) {}
    bool is_valid() const { return start.y() < end.y(); }
};

std::vector<Segment> remove_points_from_segment(const Segment& segment, const std::vector<Vec2f>& skip_points, double range)
{
    std::vector<Segment> result;
    result.push_back(segment);
    float x = segment.start.x();

    for (const Vec2f& point : skip_points) {
        std::vector<Segment> newResult;
        for (const auto& seg : result) {
            if (point.y() + range <= seg.start.y() || point.y() - range >= seg.end.y()) {
                newResult.push_back(seg);
            } else {
                if (point.y() - range > seg.start.y()) {
                    newResult.push_back(Segment(Vec2f(x, seg.start.y()), Vec2f(x, point.y() - range)));
                }
                if (point.y() + range < seg.end.y()) {
                    newResult.push_back(Segment(Vec2f(x, point.y() + range), Vec2f(x, seg.end.y())));
                }
            }
        }

        result = newResult;
    }

    result.erase(std::remove_if(result.begin(), result.end(), [](const Segment& seg) { return !seg.is_valid(); }), result.end());
    return result;
}

struct IntersectionInfo
{
    Vec2f pos;
    int   idx;
    int   pair_idx; // gap_pair idx
    float dis_from_idx;
    bool  is_forward;
};

struct PointWithFlag
{
    Vec2f pos;
    int   pair_idx; // gap_pair idx
    bool  is_forward;
};
IntersectionInfo move_point_along_polygon(
    const std::vector<Vec2f>& points, const Vec2f& startPoint, int startIdx, float offset, bool forward, int pair_idx)
{
    float            remainingDistance = offset;
    IntersectionInfo res;
    int              mod = points.size();
    if (forward) {
        int next = (startIdx + 1) % mod;
        remainingDistance -= (points[next] - startPoint).norm();
        if (remainingDistance <= 0) {
            res.idx          = startIdx;
            res.pos          = startPoint + (points[next] - startPoint).normalized() * offset;
            res.pair_idx     = pair_idx;
            res.dis_from_idx = (points[startIdx] - res.pos).norm();
            return res;
        } else {
            for (int i = (startIdx + 1) % mod; i != startIdx; i = (i + 1) % mod) {
                float segmentLength = (points[(i + 1) % mod] - points[i]).norm();
                if (remainingDistance <= segmentLength) {
                    float ratio      = remainingDistance / segmentLength;
                    res.idx          = i;
                    res.pos          = points[i] + ratio * (points[(i + 1) % mod] - points[i]);
                    res.dis_from_idx = remainingDistance;
                    res.pair_idx     = pair_idx;
                    return res;
                }
                remainingDistance -= segmentLength;
            }
            res.idx          = (startIdx - 1 + mod) % mod;
            res.pos          = points[startIdx];
            res.pair_idx     = pair_idx;
            res.dis_from_idx = (res.pos - points[res.idx]).norm();
        }
    } else {
        int next = (startIdx + 1) % mod;
        remainingDistance -= (points[startIdx] - startPoint).norm();
        if (remainingDistance <= 0) {
            res.idx          = startIdx;
            res.pos          = startPoint - (points[next] - points[startIdx]).normalized() * offset;
            res.dis_from_idx = (res.pos - points[startIdx]).norm();
            res.pair_idx     = pair_idx;
            return res;
        }
        for (int i = (startIdx - 1 + mod) % mod; i != startIdx; i = (i - 1 + mod) % mod) {
            float segmentLength = (points[(i + 1) % mod] - points[i]).norm();
            if (remainingDistance <= segmentLength) {
                float ratio      = remainingDistance / segmentLength;
                res.idx          = i;
                res.pos          = points[(i + 1) % mod] - ratio * (points[(i + 1) % mod] - points[i]);
                res.dis_from_idx = segmentLength - remainingDistance;
                res.pair_idx     = pair_idx;
                return res;
            }
            remainingDistance -= segmentLength;
        }
        res.idx          = startIdx;
        res.pos          = points[res.idx];
        res.pair_idx     = pair_idx;
        res.dis_from_idx = 0;
    }
    return res;
};

void insert_points(std::vector<PointWithFlag>& pl, int idx, Vec2f pos, int pair_idx, bool is_forward)
{
    int   next = (idx + 1) % pl.size();
    Vec2f pos1 = pl[idx].pos;
    Vec2f pos2 = pl[next].pos;
    if ((pos - pos1).squaredNorm() < EPSILON) {
        pl[idx].pair_idx   = pair_idx;
        pl[idx].is_forward = is_forward;
    } else if ((pos - pos2).squaredNorm() < EPSILON) {
        pl[next].pair_idx   = pair_idx;
        pl[next].is_forward = is_forward;
    } else {
        pl.insert(pl.begin() + idx + 1, PointWithFlag{pos, pair_idx, is_forward});
    }
}

Polylines remove_points_from_polygon(
    const Polygon& polygon, const std::vector<Vec2f>& skip_points, double range, bool is_left, Polygon& insert_skip_pg)
{
    assert(polygon.size() > 2);
    Polylines                     result;
    std::vector<PointWithFlag>    new_pl; // add intersection points for gaps, where bool indicates whether it's a gap point.
    std::vector<IntersectionInfo> inter_info;
    Vec2f                         ray          = is_left ? Vec2f(-1, 0) : Vec2f(1, 0);
    auto                          polygon_box  = get_extents(polygon);
    Point                         anchor_point = is_left ? Point{polygon_box.max[0], polygon_box.min[1]} : polygon_box.min; // rd:ld
    std::vector<Vec2f>            points;
    {
        points.reserve(polygon.points.size());
        int      idx      = polygon.closest_point_index(anchor_point);
        Polyline tmp_poly = polygon.split_at_index(idx);
        for (auto& p : tmp_poly)
            points.push_back(unscale(p).cast<float>());
        points.pop_back();
    }

    for (int i = 0; i < skip_points.size(); i++) {
        for (int j = 0; j < points.size(); j++) {
            Vec2f& p1                  = points[j];
            Vec2f& p2                  = points[(j + 1) % points.size()];
            auto [is_inter, inter_pos] = ray_intersetion_line(skip_points[i], ray, p1, p2);
            if (is_inter) {
                IntersectionInfo forward  = move_point_along_polygon(points, inter_pos, j, range, true, i);
                IntersectionInfo backward = move_point_along_polygon(points, inter_pos, j, range, false, i);
                backward.is_forward       = false;
                forward.is_forward        = true;
                inter_info.push_back(backward);
                inter_info.push_back(forward);
                break;
            }
        }
    }

    // insert point to new_pl
    for (const auto& p : points)
        new_pl.push_back({p, -1});
    std::sort(inter_info.begin(), inter_info.end(), [](const IntersectionInfo& lhs, const IntersectionInfo& rhs) {
        if (rhs.idx == lhs.idx)
            return lhs.dis_from_idx < rhs.dis_from_idx;
        return lhs.idx < rhs.idx;
    });
    for (int i = inter_info.size() - 1; i >= 0; i--) {
        insert_points(new_pl, inter_info[i].idx, inter_info[i].pos, inter_info[i].pair_idx, inter_info[i].is_forward);
    }

    {
        // set insert_pg for wipe_path
        for (auto& p : new_pl)
            insert_skip_pg.points.push_back(scaled(p.pos));
    }

    int      beg  = 0;
    bool     skip = true;
    int      i    = beg;
    Polyline pl;

    do {
        if (skip || new_pl[i].pair_idx == -1) {
            pl.points.push_back(scaled(new_pl[i].pos));
            i    = (i + 1) % new_pl.size();
            skip = false;
        } else {
            if (!pl.points.empty()) {
                pl.points.push_back(scaled(new_pl[i].pos));
                result.push_back(pl);
                pl.points.clear();
            }
            int left = new_pl[i].pair_idx;
            int j    = (i + 1) % new_pl.size();
            while (j != beg && new_pl[j].pair_idx != left) {
                if (new_pl[j].pair_idx != -1 && !new_pl[j].is_forward)
                    left = new_pl[j].pair_idx;
                j = (j + 1) % new_pl.size();
            }
            i    = j;
            skip = true;
        }
    } while (i != beg);

    if (!pl.points.empty()) {
        if (new_pl[i].pair_idx == -1)
            pl.points.push_back(scaled(new_pl[i].pos));
        result.push_back(pl);
    }
    return result;
}

Polylines contrust_gap_for_skip_points(
    const Polygon& polygon, const std::vector<Vec2f>& skip_points, float wt_width, float gap_length, Polygon& insert_skip_polygon)
{
    if (skip_points.empty()) {
        insert_skip_polygon = polygon;
        return Polylines{to_polyline(polygon)};
    }
    bool        is_left = false;
    const auto& pt      = skip_points.front();
    if (abs(pt.x()) < wt_width / 2.f) {
        is_left = true;
    }
    return remove_points_from_polygon(polygon, skip_points, gap_length, is_left, insert_skip_polygon);
};

Polygon generate_rectange_polygon(const Vec2f& wt_box_min, const Vec2f& wt_box_max)
{
    Polygon res;
    res.points.push_back(scaled(wt_box_min));
    res.points.push_back(scaled(Vec2f{wt_box_max[0], wt_box_min[1]}));
    res.points.push_back(scaled(wt_box_max));
    res.points.push_back(scaled(Vec2f{wt_box_min[0], wt_box_max[1]}));
    return res;
}

// Calculates length of extrusion line to extrude given volume
static float volume_to_length(float volume, float line_width, float layer_height)
{
    return std::max(0.f, volume / (layer_height * (line_width - layer_height * (1.f - float(M_PI) / 4.f))));
}

static float length_to_volume(float length, float line_width, float layer_height)
{
    return std::max(0.f, length * layer_height * (line_width - layer_height * (1.f - float(M_PI) / 4.f)));
}

} // anonymous namespace (NeoWipeTower file-scope geometry helpers — see s205-5a.1 tag above)

class NeoWipeTowerWriter
{
public:
    NeoWipeTowerWriter(float                                              layer_height,
                     float                                              line_width,
                     GCodeFlavor                                        flavor,
                     const std::vector<NeoWipeTower::FilamentParameters>& filament_parameters,
                     bool                                               enable_arc_fitting,
                     const std::string&                                 printer_model)
        : m_current_pos(std::numeric_limits<float>::max(), std::numeric_limits<float>::max())
        , m_current_z(0.f)
        , m_current_feedrate(0.f)
        , m_layer_height(layer_height)
        , m_extrusion_flow(0.f)
        , m_preview_suppressed(false)
        , m_elapsed_time(0.f)
        , m_gcode_flavor(flavor)
        , m_filpar(filament_parameters)
        , m_printer_model(printer_model)
    {
        // ORCA: This class is only used by non BBL printers, so set the parameter appropriately.
        // This fixes an issue where the wipe tower was using BBL tags resulting in statistics for purging in the purge tower not being displayed.
        GCodeProcessor::s_IsBBLPrinter = false;
        // adds tag for analyzer:
        std::ostringstream str;
        str << ";" << GCodeProcessor::reserved_tag(GCodeProcessor::ETags::Height) << m_layer_height
            << "\n"; // don't rely on GCodeAnalyzer knowing the layer height - it knows nothing at priming
        str << ";" << GCodeProcessor::reserved_tag(GCodeProcessor::ETags::Role) << ExtrusionEntity::role_to_string(erWipeTower) << "\n";
        m_gcode += str.str();
        change_analyzer_line_width(line_width);
    }

    NeoWipeTowerWriter& change_analyzer_line_width(float line_width)
    {
        // adds tag for analyzer:
        std::stringstream str;
        str << ";" << GCodeProcessor::reserved_tag(GCodeProcessor::ETags::Width) << line_width << "\n";
        m_gcode += str.str();
        return *this;
    }

    NeoWipeTowerWriter& set_initial_position(const Vec2f& pos, float width = 0.f, float depth = 0.f, float internal_angle = 0.f)
    {
        m_wipe_tower_width = width;
        m_wipe_tower_depth = depth;
        m_internal_angle   = internal_angle;
        m_start_pos        = this->rotate(pos);
        m_current_pos      = pos;
        return *this;
    }

    NeoWipeTowerWriter& set_position(const Vec2f& pos)
    {
        m_current_pos = pos;
        return *this;
    }

    NeoWipeTowerWriter& set_initial_tool(size_t tool)
    {
        m_current_tool = tool;
        return *this;
    }

    NeoWipeTowerWriter& set_z(float z)
    {
        m_current_z = z;
        return *this;
    }

    NeoWipeTowerWriter& set_extrusion_flow(float flow)
    {
        m_extrusion_flow = flow;
        return *this;
    }
    float get_extrusion_flow() const { return m_extrusion_flow; }   // NEOTKO_VNOZZLE_TAG

    NeoWipeTowerWriter& set_y_shift(float shift)
    {
        m_current_pos.y() -= shift - m_y_shift;
        m_y_shift = shift;
        return (*this);
    }

    NeoWipeTowerWriter& disable_linear_advance()
    {
        if (m_gcode_flavor == gcfRepRapSprinter || m_gcode_flavor == gcfRepRapFirmware)
            m_gcode += (std::string("M572 D") + std::to_string(m_current_tool) + " S0\n");
        else if (m_gcode_flavor == gcfKlipper) {
            // m_gcode += "SET_PRESSURE_ADVANCE ADVANCE=0\n"; // Snapmaker U1

        }

        else
            m_gcode += "M900 K0\n";
        return *this;
    }

    NeoWipeTowerWriter& disable_linear_advance_value(float value = 0.0)
    {
        if (m_gcode_flavor == gcfRepRapSprinter || m_gcode_flavor == gcfRepRapFirmware)
            m_gcode += (std::string("M572 D") + std::to_string(m_current_tool) + " S" + std::to_string(value) + "\n");
        else if (m_gcode_flavor == gcfKlipper) {
            m_gcode += "SET_PRESSURE_ADVANCE ADVANCE=" + Slic3r::float_to_string_decimal_point(value, 4) + "\n"; // Snapmaker U1
        }

        else
            m_gcode += "M900 K" + std::to_string(value) + "\n";
        return *this;
    }

    NeoWipeTowerWriter& switch_filament_monitoring(bool enable)
    {
        m_gcode += std::string("G4 S0\n") + "M591 " + (enable ? "R" : "S0") + "\n";
        return *this;
    }

    // Suppress / resume G-code preview in Slic3r. Slic3r will have difficulty to differentiate the various
    // filament loading and cooling moves from normal extrusion moves. Therefore the writer
    // is asked to suppres output of some lines, which look like extrusions.
    NeoWipeTowerWriter& suppress_preview()
    {
        m_preview_suppressed = true;
        return *this;
    }
    NeoWipeTowerWriter& resume_preview()
    {
        m_preview_suppressed = false;
        return *this;
    }

    NeoWipeTowerWriter& feedrate(float f)
    {
        if (f != m_current_feedrate) {
            m_gcode += "G1" + set_format_F(f) + "\n";
            m_current_feedrate = f;
        }
        return *this;
    }

    const std::string&                       gcode() const { return m_gcode; }
    const std::vector<WipeTower::Extrusion>& extrusions() const { return m_extrusions; }
    float                                    x() const { return m_current_pos.x(); }
    float                                    y() const { return m_current_pos.y(); }
    const Vec2f&                             pos() const { return m_current_pos; }
    const Vec2f                              start_pos_rotated() const { return m_start_pos; }
    const Vec2f                              pos_rotated() const { return this->rotate(m_current_pos); }
    float                                    elapsed_time() const { return m_elapsed_time; }
    float                                    get_and_reset_used_filament_length()
    {
        float temp             = m_used_filament_length;
        m_used_filament_length = 0.f;
        return temp;
    }

    // Extrude with an explicitely provided amount of extrusion.
    NeoWipeTowerWriter& extrude_explicit(
        float x, float y, float e, float f = 0.f, bool record_length = false, bool limit_volumetric_flow = true)
    {
        if (x == m_current_pos.x() && y == m_current_pos.y() && e == 0.f && (f == 0.f || f == m_current_feedrate))
            // Neither extrusion nor a travel move.
            return *this;

        float dx  = x - m_current_pos.x();
        float dy  = y - m_current_pos.y();
        float len = std::sqrt(dx * dx + dy * dy);
        if (record_length)
            m_used_filament_length += e;

        // Now do the "internal rotation" with respect to the wipe tower center
        Vec2f rotated_current_pos(this->pos_rotated());
        Vec2f rot(this->rotate(Vec2f(x, y))); // this is where we want to go

        if (!m_preview_suppressed && e > 0.f && len > 0.f) {
            // Width of a squished extrusion, corrected for the roundings of the squished extrusions.
            // This is left zero if it is a travel move.
            float width = e * m_filpar[0].filament_area / (len * m_layer_height);
            // Correct for the roundings of a squished extrusion.
            width += m_layer_height * float(1. - M_PI / 4.);
            if (m_extrusions.empty() || m_extrusions.back().pos != rotated_current_pos)
                m_extrusions.emplace_back(WipeTower::Extrusion(rotated_current_pos, 0, m_current_tool));
            m_extrusions.emplace_back(WipeTower::Extrusion(rot, width, m_current_tool));
        }

        m_gcode += "G1";
        if (std::abs(rot.x() - rotated_current_pos.x()) > (float) EPSILON)
            m_gcode += set_format_X(rot.x());

        if (std::abs(rot.y() - rotated_current_pos.y()) > (float) EPSILON)
            m_gcode += set_format_Y(rot.y());

        if (e != 0.f)
            m_gcode += set_format_E(e);

        if (f != 0.f && f != m_current_feedrate) {
            if (limit_volumetric_flow) {
                float e_speed = e / (((len == 0.f) ? std::abs(e) : len) / f * 60.f);
                f /= std::max(1.f, e_speed / m_filpar[m_current_tool].max_e_speed);
            }
            m_gcode += set_format_F(f);
        }

        // Append newline if at least one of X,Y,E,F was changed.
        // Otherwise, remove the "G1".
        if (!boost::ends_with(m_gcode, "G1"))
            m_gcode += "\n";
        else
            m_gcode.erase(m_gcode.end() - 2, m_gcode.end());

        m_current_pos.x() = x;
        m_current_pos.y() = y;

        // Update the elapsed time with a rough estimate.
        m_elapsed_time += ((len == 0.f) ? std::abs(e) : len) / m_current_feedrate * 60.f;
        return *this;
    }

    NeoWipeTowerWriter& extrude_explicit(
        const Vec2f& dest, float e, float f = 0.f, bool record_length = false, bool limit_volumetric_flow = true)
    {
        return extrude_explicit(dest.x(), dest.y(), e, f, record_length);
    }

    // Travel to a new XY position. f=0 means use the current value.
    NeoWipeTowerWriter& travel(float x, float y, float f = 0.f) { return extrude_explicit(x, y, 0.f, f); }

    NeoWipeTowerWriter& travel(const Vec2f& dest, float f = 0.f) { return extrude_explicit(dest.x(), dest.y(), 0.f, f); }

    // Extrude a line from current position to x, y with the extrusion amount given by m_extrusion_flow.
    NeoWipeTowerWriter& extrude(float x, float y, float f = 0.f)
    {
        float dx = x - m_current_pos.x();
        float dy = y - m_current_pos.y();
        return extrude_explicit(x, y, std::sqrt(dx * dx + dy * dy) * m_extrusion_flow, f, true);
    }

    NeoWipeTowerWriter& extrude(const Vec2f& dest, const float f = 0.f) { return extrude(dest.x(), dest.y(), f); }

    NeoWipeTowerWriter& rectangle(const Vec2f& ld, float width, float height, const float f = 0.f)
    {
        Vec2f corners[4];
        corners[0]           = ld;
        corners[1]           = ld + Vec2f(width, 0.f);
        corners[2]           = ld + Vec2f(width, height);
        corners[3]           = ld + Vec2f(0.f, height);
        int index_of_closest = 0;
        if (x() - ld.x() > ld.x() + width - x()) // closer to the right
            index_of_closest = 1;
        if (y() - ld.y() > ld.y() + height - y()) // closer to the top
            index_of_closest = (index_of_closest == 0 ? 3 : 2);

        travel(corners[index_of_closest].x(), y()); // travel to the closest corner
        travel(x(), corners[index_of_closest].y());

        int i = index_of_closest;
        do {
            ++i;
            if (i == 4)
                i = 0;
            extrude(corners[i], f);
        } while (i != index_of_closest);
        return (*this);
    }

    NeoWipeTowerWriter& rectangle(const WipeTower::box_coordinates& box, const float f = 0.f)
    {
        rectangle(Vec2f(box.ld.x(), box.ld.y()), box.ru.x() - box.lu.x(), box.ru.y() - box.rd.y(), f);
        return (*this);
    }

    NeoWipeTowerWriter& load(float e, float f = 0.f)
    {
        if (e == 0.f && (f == 0.f || f == m_current_feedrate))
            return *this;
        m_gcode += "G1";
        if (e != 0.f)
            m_gcode += set_format_E(e);
        if (f != 0.f && f != m_current_feedrate)
            m_gcode += set_format_F(f);
        m_gcode += "\n";
        return *this;
    }

    NeoWipeTowerWriter& retract(float e, float f = 0.f) { return load(-e, f); }

    // Loads filament while also moving towards given points in x-axis (x feedrate is limited by cutting the distance short if necessary)
    NeoWipeTowerWriter& load_move_x_advanced(float farthest_x, float loading_dist, float loading_speed, float max_x_speed = 50.f)
    {
        float time       = std::abs(loading_dist / loading_speed); // time that the move must take
        float x_distance = std::abs(farthest_x - x());             // max x-distance that we can travel
        float x_speed    = x_distance / time;                      // x-speed to do it in that time

        if (x_speed > max_x_speed) {
            // Necessary x_speed is too high - we must shorten the distance to achieve max_x_speed and still respect the time.
            x_distance = max_x_speed * time;
            x_speed    = max_x_speed;
        }

        float end_point = x() + (farthest_x > x() ? 1.f : -1.f) * x_distance;
        return extrude_explicit(end_point, y(), loading_dist, x_speed * 60.f, false, false);
    }

    // Loads filament while also moving towards given point in x-axis. Unlike the previous function, this one respects
    // both the loading_speed and x_speed. Can shorten the move.
    NeoWipeTowerWriter& load_move_x_advanced_there_and_back(float farthest_x, float e_dist, float e_speed, float x_speed)
    {
        float old_x      = x();
        float time       = std::abs(e_dist / e_speed);           // time that the whole move must take
        float x_max_dist = std::abs(farthest_x - x());           // max x-distance that we can travel
        float x_dist     = x_speed * time;                       // totel x-distance to travel during the move
        int   n          = int(x_dist / (2 * x_max_dist) + 1.f); // how many there and back moves should we do
        float r          = 2 * n * x_max_dist / x_dist;          // actual/required dist if the move is not shortened

        float end_point = x() + (farthest_x > x() ? 1.f : -1.f) * x_max_dist / r;
        for (int i = 0; i < n; ++i) {
            extrude_explicit(end_point, y(), e_dist / (2.f * n), x_speed * 60.f, false, false);
            extrude_explicit(old_x, y(), e_dist / (2.f * n), x_speed * 60.f, false, false);
        }
        return *this;
    }

    // Elevate the extruder head above the current print_z position.
    NeoWipeTowerWriter& z_hop(float hop, float f = 0.f)
    {
        m_gcode += std::string("G1") + set_format_Z(m_current_z + hop);
        if (f != 0 && f != m_current_feedrate)
            m_gcode += set_format_F(f);
        m_gcode += "\n";
        return *this;
    }

    // Lower the extruder head back to the current print_z position.
    NeoWipeTowerWriter& z_hop_reset(float f = 0.f) { return z_hop(0, f); }

    // Move to x1, +y_increment,
    // extrude quickly amount e to x2 with feed f.
    NeoWipeTowerWriter& ram(float x1, float x2, float dy, float e0, float e, float f)
    {
        extrude_explicit(x1, m_current_pos.y() + dy, e0, f, true, false);
        extrude_explicit(x2, m_current_pos.y(), e, 0.f, true, false);
        return *this;
    }

    // Let the end of the pulled out filament cool down in the cooling tube
    // by moving up and down and moving the print head left / right
    // at the current Y position to spread the leaking material.
    NeoWipeTowerWriter& cool(float x1, float x2, float e1, float e2, float f)
    {
        extrude_explicit(x1, m_current_pos.y(), e1, f, false, false);
        extrude_explicit(x2, m_current_pos.y(), e2, false, false);
        return *this;
    }

    NeoWipeTowerWriter& set_tool(size_t tool)
    {
        m_current_tool = tool;
        return *this;
    }

    // Set extruder temperature, don't wait by default.
    NeoWipeTowerWriter& set_extruder_temp(int temperature, bool wait = false)
    {
        m_gcode += "G4 S0\n"; // to flush planner queue
        m_gcode += "M" + std::to_string(wait ? 109 : 104) + " S" + std::to_string(temperature) + "\n";
        return *this;
    }

    // Wait for a period of time (seconds).
    NeoWipeTowerWriter& wait(float time)
    {
        if (time == 0.f)
            return *this;
        m_gcode += "G4 S" + Slic3r::float_to_string_decimal_point(time, 3) + "\n";
        return *this;
    }

    // Set speed factor override percentage.
    NeoWipeTowerWriter& speed_override(int speed)
    {
        m_gcode += "M220 S" + std::to_string(speed) + "\n";
        return *this;
    }

    // Let the firmware back up the active speed override value.
    NeoWipeTowerWriter& speed_override_backup()
    {
        // This is only supported by Prusa at this point (https://github.com/prusa3d/PrusaSlicer/issues/3114)
        // NEOTKO_GCODE_REPROCESSOR: dropped "|| is_snapmaker_u1()" — M220 B/R don't exist on the
        // U1's Klipper firmware (gcode_flavor=klipper, resources/profiles/Snapmaker/machine/
        // fdm_U1.json), they're a Marlin-only feature apparently copied over from an older
        // Marlin-based Snapmaker machine. Real Marlin Snapmakers (A250/A350/A400/Artisan/J1,
        // gcode_flavor=marlin2) are unaffected, they already match the flavor check below.
        if (m_gcode_flavor == gcfMarlinLegacy || m_gcode_flavor == gcfMarlinFirmware) {
            m_gcode += "M220 B\n";
        }
        return *this;
    }

    // Let the firmware restore the active speed override value.
    NeoWipeTowerWriter& speed_override_restore()
    {
        // NEOTKO_GCODE_REPROCESSOR: see speed_override_backup() above.
        if (m_gcode_flavor == gcfMarlinLegacy || m_gcode_flavor == gcfMarlinFirmware) {
            m_gcode += "M220 R\n";
        }
        return *this;
    }

    // Set digital trimpot motor
    NeoWipeTowerWriter& set_extruder_trimpot(int current)
    {
        if (m_gcode_flavor == gcfKlipper)
            return *this;
        if (m_gcode_flavor == gcfRepRapSprinter || m_gcode_flavor == gcfRepRapFirmware)
            m_gcode += "M906 E";
        else
            m_gcode += "M907 E";
        m_gcode += std::to_string(current) + "\n";
        return *this;
    }

    NeoWipeTowerWriter& flush_planner_queue()
    {
        m_gcode += "G4 S0\n";
        return *this;
    }

    // Reset internal extruder counter.
    NeoWipeTowerWriter& reset_extruder()
    {
        m_gcode += "G92 E0\n";
        return *this;
    }

    NeoWipeTowerWriter& comment_with_value(const char* comment, int value)
    {
        m_gcode += std::string(";") + comment + std::to_string(value) + "\n";
        return *this;
    }

    NeoWipeTowerWriter& set_fan(unsigned speed)
    {
        if (speed == m_last_fan_speed)
            return *this;
        if (speed == 0)
            m_gcode += "M107\n";
        else
            m_gcode += "M106 S" + std::to_string(unsigned(255.0 * speed / 100.0)) + "\n";
        m_last_fan_speed = speed;
        return *this;
    }

    NeoWipeTowerWriter& append(const std::string& text)
    {
        m_gcode += text;
        return *this;
    }

    const std::vector<Vec2f>& wipe_path() const { return m_wipe_path; }

    NeoWipeTowerWriter& add_wipe_point(const Vec2f& pt)
    {
        m_wipe_path.push_back(rotate(pt));
        return *this;
    }

    NeoWipeTowerWriter& add_wipe_point(float x, float y) { return add_wipe_point(Vec2f(x, y)); }

    // Extrude with an explicitely provided amount of extrusion.
    NeoWipeTowerWriter& extrude_arc_explicit(ArcSegment& arc,
                                           float       f             = 0.f,
                                           bool        record_length = false,
                                           LimitFlow   limit_flow    = LimitFlow::LimitPrintFlow)
    {
        float x   = (float) unscale(arc.end_point).x();
        float y   = (float) unscale(arc.end_point).y();
        float len = unscaled<float>(arc.length);
        float e   = len * m_extrusion_flow;
        if (len < (float) EPSILON && e == 0.f && (f == 0.f || f == m_current_feedrate))
            // Neither extrusion nor a travel move.
            return *this;
        if (record_length)
            m_used_filament_length += e;

        // Now do the "internal rotation" with respect to the wipe tower center
        Vec2f rotated_current_pos(this->pos_rotated());
        Vec2f rot(this->rotate(Vec2f(x, y))); // this is where we want to go

        if (!m_preview_suppressed && e > 0.f && len > 0.f) {
#if ENABLE_GCODE_VIEWER_DATA_CHECKING
            change_analyzer_mm3_per_mm(len, e);
#endif // ENABLE_GCODE_VIEWER_DATA_CHECKING
       // Width of a squished extrusion, corrected for the roundings of the squished extrusions.
       // This is left zero if it is a travel move.
            float width = e * m_filpar[0].filament_area / (len * m_layer_height);
            // Correct for the roundings of a squished extrusion.
            width += m_layer_height * float(1. - M_PI / 4.);
            if (m_extrusions.empty() || m_extrusions.back().pos != rotated_current_pos)
                m_extrusions.emplace_back(WipeTower::Extrusion(rotated_current_pos, 0, m_current_tool));
            {
                int n = arc_fit_size;
                for (int j = 0; j < n; j++) {
                    float cur_angle = arc.polar_start_theta + (float) j / n * arc.angle_radians;
                    if (cur_angle > 2 * PI)
                        cur_angle -= 2 * PI;
                    else if (cur_angle < 0)
                        cur_angle += 2 * PI;
                    Point tmp = arc.center + Point{arc.radius * std::cos(cur_angle), arc.radius * std::sin(cur_angle)};
                    m_extrusions.emplace_back(WipeTower::Extrusion(this->rotate(unscaled<float>(tmp)), width, m_current_tool));
                }
                m_extrusions.emplace_back(WipeTower::Extrusion(rot, width, m_current_tool));
            }
        }

        // if (e == 0.f) {
        //     m_gcode += set_travel_acceleration();
        // } else {
        //     m_gcode += set_normal_acceleration();
        // }

        m_gcode += arc.direction == ArcDirection::Arc_Dir_CCW ? "G3" : "G2";
        const Vec2f center_offset = this->rotate(unscaled<float>(arc.center)) - rotated_current_pos;
        m_gcode += set_format_X(rot.x());
        m_gcode += set_format_Y(rot.y());
        m_gcode += set_format_I(center_offset.x());
        m_gcode += set_format_J(center_offset.y());

        if (e != 0.f)
            m_gcode += set_format_E(e);

        if (f != 0.f && f != m_current_feedrate) {
            if (limit_flow != LimitFlow::None) {
                float e_speed = e / (((len == 0.f) ? std::abs(e) : len) / f * 60.f);
                float tmp     = m_filpar[m_current_tool].max_e_speed;
                // if (limit_flow == LimitFlow::LimitRammingFlow)
                //     tmp = m_filpar[m_current_tool].max_e_ramming_speed;
                f /= std::max(1.f, e_speed / tmp);
            }
            m_gcode += set_format_F(f);
        }

        m_current_pos.x() = x;
        m_current_pos.y() = y;

        // Update the elapsed time with a rough estimate.
        m_elapsed_time += ((len == 0.f) ? std::abs(e) : len) / m_current_feedrate * 60.f;
        m_gcode += "\n";
        return *this;
    }

    NeoWipeTowerWriter& extrude_arc(ArcSegment& arc, float f = 0.f, LimitFlow limit_flow = LimitFlow::LimitPrintFlow)
    {
        return extrude_arc_explicit(arc, f, false, limit_flow);
    }

    void generate_path(Polylines& pls, float feedrate, float retract_length, float retract_speed, bool used_fillet)
    {
        auto get_closet_idx = [this](std::vector<Segment>& corners) -> int {
            Vec2f anchor{this->m_current_pos.x(), this->m_current_pos.y()};
            int   closestIndex = -1;
            float minDistance  = std::numeric_limits<float>::max();
            for (int i = 0; i < corners.size(); ++i) {
                float distance = (corners[i].start - anchor).squaredNorm();
                if (distance < minDistance) {
                    minDistance  = distance;
                    closestIndex = i;
                }
            }
            return closestIndex;
        };
        std::vector<Segment> segments;
        if (m_enable_arc_fitting) {
            for (auto& pl : pls)
                pl.simplify_by_fitting_arc(SCALED_WIPE_TOWER_RESOLUTION);

            for (const auto& pl : pls) {
                if (pl.points.size() < 2)
                    continue;
                for (int i = 0; i < pl.fitting_result.size(); i++) {
                    if (pl.fitting_result[i].path_type == EMovePathType::Linear_move) {
                        for (int j = pl.fitting_result[i].start_point_index; j < pl.fitting_result[i].end_point_index; j++)
                            segments.push_back({unscaled<float>(pl.points[j]), unscaled<float>(pl.points[j + 1])});
                    } else {
                        int beg = pl.fitting_result[i].start_point_index;
                        int end = pl.fitting_result[i].end_point_index;
                        segments.push_back({unscaled<float>(pl.points[beg]), unscaled<float>(pl.points[end])});
                        segments.back().is_arc     = true;
                        segments.back().arcsegment = pl.fitting_result[i].arc_data;
                    }
                }
            }
            for (auto& pl : pls)
                pl.simplify(SCALED_WIPE_TOWER_RESOLUTION);

        } else {
            for (const auto& pl : pls) {
                if (pl.points.size() < 2)
                    continue;
                for (int i = 0; i < pl.size() - 1; i++) {
                    segments.push_back({unscaled<float>(pl.points[i]), unscaled<float>(pl.points[i + 1])});
                }
            }
        }

        int index_of_closest = get_closet_idx(segments);
        int i                = index_of_closest;
        travel(segments[i].start); // travel to the closest points
        segments[i].is_arc ? extrude_arc(segments[i].arcsegment, feedrate) : extrude(segments[i].end, feedrate);
        do {
            i = (i + 1) % segments.size();
            if (i == index_of_closest)
                break;
            float dx  = segments[i].start.x() - m_current_pos.x();
            float dy  = segments[i].start.y() - m_current_pos.y();
            float len = std::sqrt(dx * dx + dy * dy);
            if (len > EPSILON) {
                retract(retract_length, retract_speed);
                travel(segments[i].start, 600.);
                retract(-retract_length, retract_speed);
            }
            segments[i].is_arc ? extrude_arc(segments[i].arcsegment, feedrate) : extrude(segments[i].end, feedrate);
        } while (1);
    }

    void spiral_flat_ironing(const Vec2f& center, float area, float step_length, float feedrate)
    {
        if (step_length <= 0.f) {
            return;
        }
        float edge_length = std::sqrt(area);
        Vec2f box_max = center + Vec2f{step_length, step_length};
        Vec2f box_min = center - Vec2f{step_length, step_length};
        int n = std::ceil(edge_length / step_length / 2.f);
        if (n <= 0) {
            return;
        }
        while (n--) {
            travel(box_max.x(), m_current_pos.y(), feedrate);
            travel(m_current_pos.x(), box_max.y(), feedrate);
            travel(box_min.x(), m_current_pos.y(), feedrate);
            travel(m_current_pos.x(), box_min.y(), feedrate);

            box_max += Vec2f{step_length, step_length};
            box_min -= Vec2f{step_length, step_length};
        }
    }

    void set_is_prime(bool is_prime) { m_is_prime = is_prime; }
    bool get_is_prime() const { return m_is_prime; }
private:
    Vec2f                                              m_start_pos;
    Vec2f                                              m_current_pos;
    std::vector<Vec2f>                                 m_wipe_path;
    float                                              m_current_z;
    float                                              m_current_feedrate;
    size_t                                             m_current_tool;
    float                                              m_layer_height;
    float                                              m_extrusion_flow;
    bool                                               m_preview_suppressed;
    std::string                                        m_gcode;
    std::vector<WipeTower::Extrusion>                  m_extrusions;
    float                                              m_elapsed_time;
    float                                              m_internal_angle       = 0.f;
    float                                              m_y_shift              = 0.f;
    float                                              m_wipe_tower_width     = 0.f;
    float                                              m_wipe_tower_depth     = 0.f;
    unsigned                                           m_last_fan_speed       = 0;
    int                                                current_temp           = -1;
    float                                              m_used_filament_length = 0.f;
    GCodeFlavor                                        m_gcode_flavor;
    bool                                               m_enable_arc_fitting = false;
    const std::vector<NeoWipeTower::FilamentParameters>& m_filpar;
    std::string                                        m_printer_model;
    bool m_is_prime = false;

    // 判断是否是 Snapmaker U1 打印机
    bool is_snapmaker_u1() const { return boost::icontains(m_printer_model, "Snapmaker") && boost::icontains(m_printer_model, "U1"); }

    std::string set_format_X(float x)
    {
        m_current_pos.x() = x;
        return " X" + Slic3r::float_to_string_decimal_point(x, 3);
    }

    std::string set_format_Y(float y)
    {
        m_current_pos.y() = y;
        return " Y" + Slic3r::float_to_string_decimal_point(y, 3);
    }

    std::string set_format_Z(float z) { return " Z" + Slic3r::float_to_string_decimal_point(z, 3); }

    std::string set_format_E(float e) { return " E" + Slic3r::float_to_string_decimal_point(e, 4); }

    std::string set_format_F(float f)
    {
        char buf[64];
        sprintf(buf, " F%d", int(floor(f + 0.5f)));
        m_current_feedrate = f;
        return buf;
    }
    std::string set_format_I(float i) { return " I" + Slic3r::float_to_string_decimal_point(i, 3); }
    std::string set_format_J(float j) { return " J" + Slic3r::float_to_string_decimal_point(j, 3); }

    NeoWipeTowerWriter& operator=(const NeoWipeTowerWriter& rhs);

public:
    // Rotate the point around center of the wipe tower about given angle (in degrees)
    Vec2f rotate(Vec2f pt) const
    {
        pt.x() -= m_wipe_tower_width / 2.f;
        pt.y() += m_y_shift - m_wipe_tower_depth / 2.f;
        double angle = m_internal_angle * float(M_PI / 180.);
        double c     = cos(angle);
        double s     = sin(angle);
        Vec2f  result(float(pt.x() * c - pt.y() * s) + m_wipe_tower_width / 2.f, float(pt.x() * s + pt.y() * c) + m_wipe_tower_depth / 2.f);

        return result;
    }

}; // class NeoWipeTowerWriter

WipeTower::ToolChangeResult NeoWipeTower::construct_tcr(NeoWipeTowerWriter& writer, bool priming, size_t old_tool, bool is_finish) const
{
    WipeTower::ToolChangeResult result;
    result.priming         = priming;
    result.initial_tool    = int(old_tool);
    result.new_tool        = int(m_current_tool);
    result.print_z         = m_z_pos;
    result.layer_height    = m_layer_height;
    result.elapsed_time    = writer.elapsed_time();
    result.start_pos       = writer.start_pos_rotated();
    result.end_pos         = priming ? writer.pos() : writer.pos_rotated();
    result.gcode           = std::move(writer.gcode());
    result.extrusions      = std::move(writer.extrusions());
    result.wipe_path       = std::move(writer.wipe_path());
    result.is_finish_first = is_finish;
    return result;
}

NeoWipeTower::NeoWipeTower(const PrintConfig&                     config,
                       const PrintRegionConfig&               default_region_config,
                       int                                    plate_idx,
                       Vec3d                                  plate_origin,
                       const std::vector<std::vector<float>>& wiping_matrix,
                       size_t                                 initial_tool,
                       bool                                   neotko_libre_mode)
    : m_neotko_libre_mode(neotko_libre_mode)
    , m_semm(config.single_extruder_multi_material.value)
    , m_enable_filament_ramming(config.enable_filament_ramming.value)
    , m_wipe_tower_pos(config.wipe_tower_x.get_at(plate_idx), config.wipe_tower_y.get_at(plate_idx))
    , m_wipe_tower_width(float(config.prime_tower_width))
    , m_wipe_tower_rotation_angle(float(config.wipe_tower_rotation_angle))
    , m_wipe_tower_brim_width(float(config.prime_tower_brim_width))
    , m_prime_tower_brim_chamfer(config.prime_tower_brim_chamfer)
    , m_prime_tower_brim_chamfer_max_width(float(config.prime_tower_brim_chamfer_max_width))
    , m_wipe_tower_cone_angle(float(config.wipe_tower_cone_angle))
    , m_extra_flow(float(config.wipe_tower_extra_flow / 100.))
    , m_extra_spacing_wipe(float(config.wipe_tower_extra_spacing / 100. * config.wipe_tower_extra_flow / 100.))
    , m_extra_spacing_ramming(float(config.wipe_tower_extra_spacing / 100.))
    , m_local_z_wipe_tower_purge_lines(float(config.local_z_wipe_tower_purge_lines))
    , m_neo_purge_compaction(float(config.neotower_purge_compaction)) // NEOTKO_NEOTOWER_TAG s104
    // Never with the private tower type: the zigurat is a safety net for NeoTower's own walls.
    , m_neo_zigurat(config.neotower_zigurat.value && config.neotko_tower_type.value != nttPrivate) // NEOTKO_NEOTOWER_TAG s104
    , m_neo_no_ramming(config.neotower_no_ramming.value)              // NEOTKO_NEOTOWER_TAG s310
    , m_y_shift(0.f)
    , m_z_pos(0.f)
    , m_bridging(float(config.wipe_tower_bridging))
    , m_no_sparse_layers(config.wipe_tower_no_sparse_layers)
    , m_gcode_flavor(config.gcode_flavor)
    , m_travel_speed(float(get_value_at(config, config.travel_speed, ConfigFlowDomain::Process, initial_tool)))
    , m_infill_speed(float(get_value_at(config, default_region_config.sparse_infill_speed, ConfigFlowDomain::Process, initial_tool)))
    , m_perimeter_speed(float(get_value_at(config, default_region_config.inner_wall_speed, ConfigFlowDomain::Process, initial_tool)))
    , m_current_tool(initial_tool)
    , wipe_volumes(wiping_matrix)
    , m_wipe_tower_max_purge_speed(float(config.wipe_tower_max_purge_speed))
    , m_change_pressure(config.enable_change_pressure_when_wiping)
    , m_change_pressure_value(config.ramming_pressure_advance_value)
    , m_ramming_width_ratio(config.ramming_line_width_ratio)
    , m_enable_arc_fitting(config.enable_arc_fitting)
    , m_used_fillet(config.wipe_tower_fillet_wall)
    , m_use_gap_wall(config.wipe_tower_wall_gap.value)
    , m_rib_width(config.wipe_tower_rib_width)
    , m_extra_rib_length(config.wipe_tower_extra_rib_length)
    // The private tower type handles the wall itself: its TCRs keep the plain rectangle
    // geometry here (Rib would square the tower width).
    , m_wall_type(config.neotko_tower_type.value == nttPrivate ? (int) wtwRectangle : (int) config.wipe_tower_wall_type)
{
    // Read absolute value of first layer speed, if given as percentage,
    // it is taken over following default. Speeds from config are not
    // easily accessible here.
    const float default_speed = 60.f;
    m_first_layer_speed       = config.initial_layer_speed.values.front();
    if (m_first_layer_speed == 0.f) // just to make sure autospeed doesn't break it.
        m_first_layer_speed = default_speed / 2.f;

    // Autospeed may be used...
    if (m_infill_speed == 0.f)
        m_infill_speed = 80.f;
    if (m_perimeter_speed == 0.f)
        m_perimeter_speed = 80.f;

    // If this is a single extruder MM printer, we will use all the SE-specific config values.
    // Otherwise, the defaults will be used to turn off the SE stuff.
    if (m_semm) {
        m_cooling_tube_retraction = float(config.cooling_tube_retraction);
        m_cooling_tube_length     = float(config.cooling_tube_length);
        m_parking_pos_retraction  = float(config.parking_pos_retraction);
        m_extra_loading_move      = float(config.extra_loading_move);
        m_set_extruder_trimpot    = config.high_current_on_filament_swap;
    }

    m_is_mk4mmu3 = boost::icontains(config.printer_notes.value, "PRINTER_MODEL_MK4") && boost::icontains(config.printer_notes.value, "MMU");

    // 保存打印机型号信息
    m_printer_model = config.printer_model.value;

    // Calculate where the priming lines should be - very naive test not detecting parallelograms etc.
    const std::vector<Vec2d>& bed_points = config.printable_area.values;
    BoundingBoxf              bb(bed_points);
    m_bed_width = float(bb.size().x());
    m_bed_shape = (bed_points.size() == 4 ? RectangularBed : CircularBed);

    if (m_bed_shape == CircularBed) {
        // this may still be a custom bed, check that the points are roughly on a circle
        double r2     = std::pow(m_bed_width / 2., 2.);
        double lim2   = std::pow(m_bed_width / 10., 2.);
        Vec2d  center = bb.center();
        for (const Vec2d& pt : bed_points)
            if (std::abs(std::pow(pt.x() - center.x(), 2.) + std::pow(pt.y() - center.y(), 2.) - r2) > lim2) {
                m_bed_shape = CustomBed;
                break;
            }
    }

    m_bed_bottom_left = m_bed_shape == RectangularBed ? Vec2f(bed_points.front().x(), bed_points.front().y()) : Vec2f::Zero();
}

void NeoWipeTower::set_extruder(size_t idx, const PrintConfig& config)
{
    // NEOTKO_NEOTOWER_TAG s137b — RESTAURADO el guard original. NeoTower::generate
    // registra solo los tools USADOS (std::set), que puede tener huecos (p.ej. un
    // stripe con T1 count=0 → tools {T0,T2}). Con un push_back único, set_extruder(2)
    // dejaba m_filpar.size()=2 e indexaba [2] → OOB → heap corruption (EXC_BAD_ACCESS
    // 0x434f4e44 "COND" en ramming_speed.push_back). El while crece hasta idx+1
    // rellenando los huecos con FilamentParameters por defecto (seguro).
    while (m_filpar.size() < idx + 1)   // makes sure the required element is in the vector
        m_filpar.push_back(FilamentParameters());

    m_filpar[idx].material = config.filament_type.get_at(idx);
    m_filpar[idx].is_soluble = config.wipe_tower_filament == 0 ? config.filament_soluble.get_at(idx) :
                               (idx != size_t(config.wipe_tower_filament - 1));
    m_filpar[idx].temperature = get_value_at(config, config.nozzle_temperature, ConfigFlowDomain::Filament, idx);
    m_filpar[idx].first_layer_temperature              = get_value_at(config, config.nozzle_temperature_initial_layer, ConfigFlowDomain::Filament, idx);
    m_filpar[idx].filament_minimal_purge_on_wipe_tower = get_value_at(config, config.filament_minimal_purge_on_wipe_tower, ConfigFlowDomain::Filament, idx);
    m_filpar[idx].flat_iron_area                       = config.filament_tower_ironing_area.get_at(idx);
    m_filpar[idx].pressure_advance = get_value_at(config, config.enable_pressure_advance, ConfigFlowDomain::Filament, idx) ?
                                     float(get_value_at(config, config.pressure_advance, ConfigFlowDomain::Filament, idx)) : -1.f;

    // If this is a single extruder MM printer, we will use all the SE-specific config values.
    // Otherwise, the defaults will be used to turn off the SE stuff.
    if (m_semm) {
        m_filpar[idx].loading_speed                   = float(config.filament_loading_speed.get_at(idx));
        m_filpar[idx].loading_speed_start             = float(config.filament_loading_speed_start.get_at(idx));
        m_filpar[idx].unloading_speed                 = float(config.filament_unloading_speed.get_at(idx));
        m_filpar[idx].unloading_speed_start           = float(config.filament_unloading_speed_start.get_at(idx));
        m_filpar[idx].delay                           = float(config.filament_toolchange_delay.get_at(idx));
        m_filpar[idx].cooling_moves                   = config.filament_cooling_moves.get_at(idx);
        m_filpar[idx].cooling_initial_speed           = float(config.filament_cooling_initial_speed.get_at(idx));
        m_filpar[idx].cooling_final_speed             = float(config.filament_cooling_final_speed.get_at(idx));
        m_filpar[idx].filament_stamping_loading_speed = float(config.filament_stamping_loading_speed.get_at(idx));
        m_filpar[idx].filament_stamping_distance      = float(config.filament_stamping_distance.get_at(idx));
    }

    m_filpar[idx].filament_area = float(
        (M_PI / 4.f) *
        pow(config.filament_diameter.get_at(idx), 2)); // all extruders are assumed to have the same filament diameter at this point
    float nozzle_diameter         = float(config.nozzle_diameter.get_at(idx));
    m_filpar[idx].nozzle_diameter = nozzle_diameter; // to be used in future with (non-single) multiextruder MM

    float max_vol_speed = float(get_value_at(config, config.filament_max_volumetric_speed, ConfigFlowDomain::Filament, idx));
    if (max_vol_speed != 0.f)
        m_filpar[idx].max_e_speed = (max_vol_speed / filament_area());

    // NEOTKO_VNOZZLE_TAG — virtual nozzles: the tools may differ, and stock keeps whichever tool
    // was set LAST. The tower STRUCTURE (walls, empty grid, cone, brim) keeps the stock line of the
    // WIDEST tool (all tools are set, used or not); each tool's PURGE uses its own width instead
    // (toolchange_Wipe). A tower made of 0.25 lines everywhere was too weak and got dragged
    // (U1-C test, 16-dic). Off => stock line.
    m_neotko_vn = config.neotko_vnozzle_enabled.value;
    if (m_neotko_vn) {
        if (!m_neotko_vn_width_set || nozzle_diameter * Width_To_Nozzle_Ratio > m_perimeter_width)
            m_perimeter_width = nozzle_diameter * Width_To_Nozzle_Ratio;
        m_neotko_vn_width_set = true;
    } else
    m_perimeter_width = nozzle_diameter * Width_To_Nozzle_Ratio; // all extruders are now assumed to have the same diameter

    if (m_semm) {
        std::istringstream stream{config.filament_ramming_parameters.get_at(idx)};
        float              speed = 0.f;
        stream >> m_filpar[idx].ramming_line_width_multiplicator >> m_filpar[idx].ramming_step_multiplicator;
        m_filpar[idx].ramming_line_width_multiplicator /= 100;
        m_filpar[idx].ramming_step_multiplicator /= 100;
        while (stream >> speed)
            m_filpar[idx].ramming_speed.push_back(speed);
        // ramming_speed now contains speeds to be used for every 0.25s piece of the ramming line.
        // This allows to have the ramming flow variable. The 0.25s value is how it is saved in config
        // and the same time step has to be used when the ramming is performed.
    } else {
        // We will use the same variables internally, but the correspondence to the configuration options will be different.
        float vol                                      = get_value_at(config, config.filament_multitool_ramming_volume, ConfigFlowDomain::Filament, idx);
        float flow                                     = get_value_at(config, config.filament_multitool_ramming_flow, ConfigFlowDomain::Filament, idx);
        m_filpar[idx].multitool_ramming                = get_value_at(config, config.filament_multitool_ramming, ConfigFlowDomain::Filament, idx) && vol > 0.f && flow > 0.f;
        m_filpar[idx].ramming_line_width_multiplicator = m_ramming_width_ratio;
        m_filpar[idx].ramming_step_multiplicator       = 1.;

        // Now the ramming speed vector. In this case it contains just one value (flow).
        // The time is calculated and saved separately. This is here so that the MM ramming
        // is not limited by the 0.25s granularity - it is not possible to create a SEMM-style
        // ramming_speed vector that would respect both the volume and flow (because of
        // rounding issues with small volumes and high flow).
        m_filpar[idx].ramming_speed.push_back(flow);
        m_filpar[idx].multitool_ramming_time = flow > 0.f ? vol / flow : 0.f;
        m_filpar[idx].multitool_ramming_volume = vol;
    }

    m_used_filament_length.resize(
        std::max(m_used_filament_length.size(), idx + 1)); // makes sure that the vector is big enough so we don't have to check later

    m_filpar[idx].retract_length = get_value_at(config, config.retraction_length, ConfigFlowDomain::Filament, idx);
    m_filpar[idx].retract_speed  = get_value_at(config, config.retraction_speed, ConfigFlowDomain::Filament, idx);
}

// Returns gcode to prime the nozzles at the front edge of the print bed.
std::vector<WipeTower::ToolChangeResult> NeoWipeTower::prime(
    // print_z of the first layer.
    float initial_layer_print_height,
    // Extruder indices, in the order to be primed. The last extruder will later print the wipe tower brim, print brim and the object.
    const std::vector<unsigned int>& tools,
    // If true, the last priming are will be the same as the other priming areas, and the rest of the wipe will be performed inside the wipe
    // tower. If false, the last priming are will be large enough to wipe the last extruder sufficiently.
    bool /*last_wipe_inside_wipe_tower*/)
{
    this->set_layer(initial_layer_print_height, initial_layer_print_height, tools.size(), true, false);
    m_current_tool = tools.front();

    // The Prusa i3 MK2 has a working space of [0, -2.2] to [250, 210].
    // Due to the XYZ calibration, this working space may shrink slightly from all directions,
    // therefore the homing position is shifted inside the bed by 0.2 in the firmware to [0.2, -2.0].
    //	WipeTower::box_coordinates cleaning_box(xy(0.5f, - 1.5f), m_wipe_tower_width, wipe_area);

    float                      prime_section_width = std::min(0.9f * m_bed_width / tools.size(), 60.f);
    WipeTower::box_coordinates cleaning_box(Vec2f(0.02f * m_bed_width, 0.01f + m_perimeter_width / 2.f), prime_section_width, 100.f);
    if (m_bed_shape == CircularBed) {
        cleaning_box           = WipeTower::box_coordinates(Vec2f(0.f, 0.f), prime_section_width, 100.f);
        float total_width_half = tools.size() * prime_section_width / 2.f;
        cleaning_box.translate(-total_width_half,
                               -std::sqrt(std::max(0.f, std::pow(m_bed_width / 2, 2.f) - std::pow(1.05f * total_width_half, 2.f))));
    } else
        cleaning_box.translate(m_bed_bottom_left);

    std::vector<WipeTower::ToolChangeResult> results;

    // Iterate over all priming toolchanges and push respective ToolChangeResults into results vector.
    for (size_t idx_tool = 0; idx_tool < tools.size(); ++idx_tool) {
        size_t old_tool = m_current_tool;

        NeoWipeTowerWriter writer(m_layer_height, m_perimeter_width, m_gcode_flavor, m_filpar, m_enable_arc_fitting, m_printer_model);
        writer.set_extrusion_flow(m_extrusion_flow).set_z(m_z_pos).set_initial_tool(m_current_tool);
        writer.set_is_prime(true);

        // This is the first toolchange - initiate priming
        if (idx_tool == 0) {
            writer
                .append(";--------------------\n"
                        "; CP PRIMING START\n")
                .append(";--------------------\n")
                .speed_override_backup();
            // NEOTKO_GCODE_REPROCESSOR: skip the priming-block M220 S100 reset in LibreMode, see
            // m_neotko_libre_mode in NeoWipeTower.hpp.
            if (!m_neotko_libre_mode)
                writer.speed_override(100);
            writer
                .set_initial_position(Vec2f::Zero()) // Always move to the starting position
                .travel(cleaning_box.ld, 7200);
            if (m_set_extruder_trimpot)
                writer.set_extruder_trimpot(750); // Increase the extruder driver current to allow fast ramming.
        } else
            writer.set_initial_position(results.back().end_pos);

        unsigned int tool = tools[idx_tool];
        m_left_to_right   = true;
        toolchange_Change(writer, tool, m_filpar[tool].material); // Select the tool, set a speed override for soluble and flex materials.
        toolchange_Load(writer, cleaning_box);                    // Prime the tool.
        if (idx_tool + 1 == tools.size()) {
            // Last tool should not be unloaded, but it should be wiped enough to become of a pure color.
            if (idx_tool == 0)
                toolchange_Wipe(writer, cleaning_box, wipe_volumes[tools[idx_tool]][tool]);
            else
                toolchange_Wipe(writer, cleaning_box, wipe_volumes[tools[idx_tool - 1]][tool]);
        } else {
            // Ram the hot material out of the melt zone, retract the filament into the cooling tubes and let it cool.
            // writer.travel(writer.x(), writer.y() + m_perimeter_width, 7200);
            toolchange_Wipe(writer, cleaning_box, 20.f);
            WipeTower::box_coordinates box = cleaning_box;
            box.translate(0.f, writer.y() - cleaning_box.ld.y() + m_perimeter_width);
            toolchange_Unload(writer, box, m_filpar[m_current_tool].material, m_filpar[m_current_tool].first_layer_temperature,
                              m_filpar[tools[idx_tool + 1]].first_layer_temperature);
            cleaning_box.translate(prime_section_width, 0.f);
            writer.travel(cleaning_box.ld, 7200);
        }
        ++m_num_tool_changes;

        // Ask our writer about how much material was consumed:
        if (m_current_tool < m_used_filament_length.size())
            m_used_filament_length[m_current_tool] += writer.get_and_reset_used_filament_length();

        // This is the last priming toolchange - finish priming
        if (idx_tool + 1 == tools.size()) {
            // Reset the extruder current to a normal value.
            if (m_set_extruder_trimpot)
                writer.set_extruder_trimpot(550);
            writer.speed_override_restore()
                .feedrate(m_travel_speed * 60.f)
                .flush_planner_queue()
                .reset_extruder()
                .append("; CP PRIMING END\n"
                        ";------------------\n"
                        "\n\n");
        }

        results.emplace_back(construct_tcr(writer, true, old_tool, true));
    }

    m_old_temperature = -1; // If the priming is turned off in config, the temperature changing commands will not actually appear
                            // in the output gcode - we should not remember emitting them (we will output them twice in the worst case)

    return results;
}

WipeTower::ToolChangeResult NeoWipeTower::emit_planned_tool_change(const WipeTowerInfo::ToolChange *tool_change)
{
    if (tool_change != nullptr && m_current_tool != tool_change->old_tool) {
        BOOST_LOG_TRIVIAL(warning) << "Wipe tower tool state mismatch, realigning to planned toolchange"
                                   << " layer_z=" << (m_layer_info != m_plan.end() ? m_layer_info->z : -1.f)
                                   << " current_tool=" << m_current_tool
                                   << " planned_old_tool=" << tool_change->old_tool
                                   << " planned_new_tool=" << tool_change->new_tool;
        m_current_tool = tool_change->old_tool;
    }

    const size_t tool     = tool_change != nullptr ? tool_change->new_tool : LEGACY_NO_TOOL;
    const size_t old_tool = m_current_tool;
    float wipe_area    = 0.f;
    float wipe_volume  = 0.f;

    if (tool_change != nullptr) {
        wipe_volume = tool_change->wipe_volume;
        wipe_area   = tool_change->required_depth;
    }

    WipeTower::box_coordinates cleaning_box(Vec2f(m_perimeter_width / 2.f, m_perimeter_width / 2.f), m_wipe_tower_width - m_perimeter_width,
                                            (!is_no_tool_sentinel(tool) ? wipe_area + m_depth_traversed - 0.5f * m_perimeter_width :
                                                                          m_wipe_tower_depth - m_perimeter_width));

    NeoWipeTowerWriter writer(m_layer_height, m_perimeter_width, m_gcode_flavor, m_filpar, m_enable_arc_fitting, m_printer_model);
    writer.set_extrusion_flow(m_extrusion_flow)
        .set_z(m_z_pos)
        .set_initial_tool(m_current_tool)
        .set_y_shift(m_y_shift + (!is_no_tool_sentinel(tool) && (m_current_shape == SHAPE_REVERSED) ?
                                      m_layer_info->depth - m_layer_info->toolchanges_depth() :
                                      0.f))
        .append(";--------------------\n"
                "; CP TOOLCHANGE START\n");

    if (!is_no_tool_sentinel(tool)) {
        writer.comment_with_value(" toolchange #", m_num_tool_changes + 1); // the number is zero-based
        writer
            .append(std::string("; material : " + (m_current_tool < m_filpar.size() ? m_filpar[m_current_tool].material : "(NONE)") +
                                " -> " + m_filpar[tool].material + "\n")
                        .c_str())
            .append(";--------------------\n");
    }

    writer.speed_override_backup();
    // NEOTKO_GCODE_REPROCESSOR: skip the toolchange M220 S100 reset in LibreMode, see
    // m_neotko_libre_mode in NeoWipeTower.hpp.
    if (!m_neotko_libre_mode)
        writer.speed_override(100);

    Vec2f initial_position = cleaning_box.ld + Vec2f(0.f, m_depth_traversed);
    writer.set_initial_position(initial_position, m_wipe_tower_width, m_wipe_tower_depth, m_internal_rotation);

    // Increase the extruder driver current to allow fast ramming.
    if (m_set_extruder_trimpot)
        writer.set_extruder_trimpot(750);

    m_active_tool_change = tool_change;

    // Ram the hot material out of the melt zone, retract the filament into the cooling tubes and let it cool.
    if (!is_no_tool_sentinel(tool)) { // This is not the last change.
        writer.append(";" + GCodeProcessor::reserved_tag(GCodeProcessor::ETags::Wipe_Tower_Start) + "\n");
        auto new_tool_temp = is_first_layer() ? m_filpar[tool].first_layer_temperature : m_filpar[tool].temperature;
        toolchange_Unload(writer, cleaning_box, m_filpar[m_current_tool].material,
                          (is_first_layer() ? m_filpar[m_current_tool].first_layer_temperature : m_filpar[m_current_tool].temperature),
                          new_tool_temp);
        toolchange_Change(writer, tool, m_filpar[tool].material); // Change the tool, set a speed override for soluble and flex materials.
        toolchange_Load(writer, cleaning_box);
        writer.travel(writer.x(), writer.y() - m_perimeter_width); // cooling and loading were done a bit down the road
        toolchange_Wipe(writer, cleaning_box, wipe_volume); // Wipe the newly loaded filament until the end of the assigned wipe area.
        writer.append(";" + GCodeProcessor::reserved_tag(GCodeProcessor::ETags::Wipe_Tower_End) + "\n");
        ++m_num_tool_changes;
    } else
        toolchange_Unload(writer, cleaning_box, m_filpar[m_current_tool].material, m_filpar[m_current_tool].temperature,
                          m_filpar[m_current_tool].temperature);

    m_active_tool_change = nullptr;
    m_depth_traversed += wipe_area;

    if (m_set_extruder_trimpot)
        writer.set_extruder_trimpot(550); // Reset the extruder current to a normal value.
    writer.speed_override_restore();
    writer.feedrate(m_travel_speed * 60.f)
        .flush_planner_queue()
        .reset_extruder()
        .append("; CP TOOLCHANGE END\n"
                ";------------------\n"
                "\n\n");

    // Ask our writer about how much material was consumed:
    if (m_current_tool < m_used_filament_length.size())
        m_used_filament_length[m_current_tool] += writer.get_and_reset_used_filament_length();

    WipeTower::ToolChangeResult result = construct_tcr(writer, false, old_tool, false);
    result.purge_volume                = wipe_volume;
    return result;
}

WipeTower::ToolChangeResult NeoWipeTower::tool_change(size_t tool)
{
    const WipeTowerInfo::ToolChange *planned_tool_change = nullptr;
    if (!is_no_tool_sentinel(tool)) {
        for (const WipeTowerInfo::ToolChange &entry : m_layer_info->tool_changes) {
            if (entry.old_tool == m_current_tool && entry.new_tool == tool) {
                planned_tool_change = &entry;
                break;
            }
        }
        if (planned_tool_change == nullptr) {
            for (const WipeTowerInfo::ToolChange &entry : m_layer_info->tool_changes) {
                if (entry.new_tool == tool) {
                    planned_tool_change = &entry;
                    break;
                }
            }
        }
        if (planned_tool_change == nullptr) {
            std::ostringstream planned_sequence;
            for (size_t idx = 0; idx < m_layer_info->tool_changes.size(); ++idx) {
                if (idx != 0)
                    planned_sequence << ",";
                planned_sequence << m_layer_info->tool_changes[idx].old_tool << "->" << m_layer_info->tool_changes[idx].new_tool;
            }
            BOOST_LOG_TRIVIAL(error) << "Wipe tower toolchange not found in plan"
                                     << " layer_z=" << (m_layer_info != m_plan.end() ? m_layer_info->z : -1.f)
                                     << " current_tool=" << m_current_tool
                                     << " requested_new_tool=" << tool
                                     << " planned_sequence=[" << planned_sequence.str() << "]";
            return {};
        }
    }

    return emit_planned_tool_change(planned_tool_change);
}

WipeTower::ToolChangeResult NeoWipeTower::local_z_tool_change(size_t new_tool,
                                                            const WipeTower::box_coordinates& cleaning_box,
                                                            float wipe_volume)
{
    const size_t old_tool = m_current_tool;

    NeoWipeTowerWriter writer(m_layer_height, m_perimeter_width, m_gcode_flavor, m_filpar, m_enable_arc_fitting, m_printer_model);
    writer.set_extrusion_flow(m_extrusion_flow)
        .set_z(m_z_pos)
        .set_initial_tool(m_current_tool)
        .append(";--------------------\n"
                "; CP TOOLCHANGE START\n");

    writer.comment_with_value(" toolchange #", m_num_tool_changes + 1);
    writer.append(std::string("; material : " + (m_current_tool < m_filpar.size() ? m_filpar[m_current_tool].material : "(NONE)") + " -> " +
                              m_filpar[new_tool].material + "\n")
                      .c_str())
        .append(";--------------------\n");
    writer.append(";" + GCodeProcessor::reserved_tag(GCodeProcessor::ETags::Wipe_Tower_Start) + "\n");

    writer.speed_override_backup();
    // NEOTKO_GCODE_REPROCESSOR: skip the local-Z toolchange M220 S100 reset in LibreMode, see
    // m_neotko_libre_mode in NeoWipeTower.hpp.
    if (!m_neotko_libre_mode)
        writer.speed_override(100);
    writer.set_initial_position(cleaning_box.ld, m_wipe_tower_width, m_wipe_tower_depth, 0.f);

    if (m_set_extruder_trimpot)
        writer.set_extruder_trimpot(750);

    const int old_tool_temp = is_first_layer() ? m_filpar[m_current_tool].first_layer_temperature : m_filpar[m_current_tool].temperature;
    const int new_tool_temp = is_first_layer() ? m_filpar[new_tool].first_layer_temperature : m_filpar[new_tool].temperature;

    toolchange_Unload(writer, cleaning_box, m_filpar[m_current_tool].material, old_tool_temp, new_tool_temp);
    toolchange_Change(writer, new_tool, m_filpar[new_tool].material);
    toolchange_Load(writer, cleaning_box);
    writer.travel(writer.x(), writer.y() - neotko_ram_base_width(size_t(m_current_tool)) * m_filpar[m_current_tool].ramming_line_width_multiplicator);
    toolchange_Wipe(writer, cleaning_box, wipe_volume);
    writer.append(";" + GCodeProcessor::reserved_tag(GCodeProcessor::ETags::Wipe_Tower_End) + "\n");

    ++m_num_tool_changes;

    if (m_set_extruder_trimpot)
        writer.set_extruder_trimpot(550);
    writer.speed_override_restore();
    writer.feedrate(m_travel_speed * 60.f)
        .flush_planner_queue()
        .reset_extruder()
        .append("; CP TOOLCHANGE END\n"
                ";------------------\n"
                "\n\n");

    if (m_current_tool < m_used_filament_length.size())
        m_used_filament_length[m_current_tool] += writer.get_and_reset_used_filament_length();

    // toolchange_Change already updated m_current_tool, but be explicit
    // so construct_tcr returns the correct new_tool for the caller.
    m_current_tool = new_tool;

    WipeTower::ToolChangeResult result = construct_tcr(writer, false, old_tool, false);
    result.purge_volume                = wipe_volume;
    return result;
}

float NeoWipeTower::predict_ramming_end_x(int old_tool, float layer_height) const
{
    float line_width = neotko_ram_base_width(size_t(old_tool)) * m_filpar[old_tool].ramming_line_width_multiplicator;

    // Same xl/xr as Unload, using actual ramming line_width for the offset
    float xl = m_perimeter_width / 2.f + 1.f * line_width;
    float xr = m_wipe_tower_width - m_perimeter_width / 2.f - 1.f * line_width;

    // Same condition as Unload (L1654)
    // NEOTKO_NEOTOWER_TAG s310 — with neotower_no_ramming the nozzle travels to the
    // ramming start and deposits nothing, so it ends exactly where it started (xl).
    bool do_ramming = !m_neo_no_ramming &&
                      ((m_semm && m_enable_filament_ramming) || m_filpar[old_tool].multitool_ramming);
    if (!do_ramming)
        return xl; // nozzle stays at ramming_start_pos

    // Non-SEMM: compute actual total ramming length from volume, then determine end position by parity of full lines
    if (!m_semm && m_filpar[old_tool].multitool_ramming) {
        float cross_sect  = layer_height * (line_width - layer_height * (1.f - (float)M_PI / 4.f));
        float total_len   = cross_sect > 0.f ? m_filpar[old_tool].multitool_ramming_volume / cross_sect : 0.f;
        float tower_width = xr - xl;
        if (tower_width <= WT_EPSILON)
            return xr;
        int   full_lines  = (int)(total_len / tower_width);
        float remainder   = total_len - full_lines * tower_width;
        // even full_lines → last partial line goes right → end at xl + remainder
        // odd full_lines  → last partial line goes left  → end at xr - remainder
        return (full_lines % 2 == 0) ? (xl + remainder) : (xr - remainder);
    }

    // SEMM: ramming_speed.size() equals number of lines; odd → ends at xr, even → ends at xl
    int N = (int) m_filpar[old_tool].ramming_speed.size();
    return (N % 2 == 1) ? xr : xl;
}

// Ram the hot material out of the melt zone, retract the filament into the cooling tubes and let it cool.
void NeoWipeTower::toolchange_Unload(NeoWipeTowerWriter&                 writer,
                                   const WipeTower::box_coordinates& cleaning_box,
                                   const std::string&                current_material,
                                   const int                         old_temperature,
                                   const int                         new_temperature)
{
    float xl = cleaning_box.ld.x() + 1.f * m_perimeter_width;
    float xr = cleaning_box.rd.x() - 1.f * m_perimeter_width;

    const float line_width = neotko_ram_base_width(size_t(m_current_tool)) *
                             m_filpar[m_current_tool].ramming_line_width_multiplicator; // desired ramming line thickness
    const float y_step = line_width * m_filpar[m_current_tool].ramming_step_multiplicator *
                         m_extra_spacing_ramming; // spacing between lines in mm

    const Vec2f ramming_start_pos = Vec2f(xl, cleaning_box.ld.y() + m_depth_traversed + y_step / 2.f);

    writer.append("; CP TOOLCHANGE UNLOAD\n").change_analyzer_line_width(line_width);

    // Ramming pressure advance (enable_change_pressure_when_wiping) goes to the OUTGOING tool, which
    // stays active until the T command; restore its filament's value after the ram. When the firmware
    // manages pressure advance (enable_pressure_advance off) there is no value to restore, so leave it
    // alone: the head keeps its calibrated K. Ported from LixNix's fork (Snapmaker/OrcaSlicer#714).
    const float restore_pressure_advance = m_filpar[m_current_tool].pressure_advance;
    const bool  change_pressure          = m_change_pressure && restore_pressure_advance >= 0.f;
    bool        pressure_advance_changed = false;

    unsigned i      = 0;       // iterates through ramming_speed
    m_left_to_right = true;    // current direction of ramming
    float remaining = xr - xl; // keeps track of distance to the next turnaround
    float e_done    = 0;       // measures E move done from each segment

    // Orca: Do ramming when SEMM and ramming is enabled or when multi tool head when ramming is enabled on the multi tool.
    // NEOTKO_NEOTOWER_TAG s310 — split in two: filament_ramming is the stock predicate
    // (does the FILAMENT profile ask for a ramming deposit), do_ramming now only governs
    // the tower VISIT (travel in / travel out). See the neotower_no_ramming block below.
    const bool filament_ramming = (m_semm && m_enable_filament_ramming) || m_filpar[m_current_tool].multitool_ramming;
    const bool cold_ramming = m_is_mk4mmu3;

    // NEOTKO_MPSCHEDULER_TAG s79b — sandwich sublayer TCs: keep the TRAVEL to the tower
    // (drip-control visit, still gated by do_ramming) but skip the ramming EXTRUSION
    // (deposit). On a multi-tool machine the filament swap is done by the printer macro,
    // so the tower ramming is redundant — and in the small sandwich box it ate the box,
    // starving the useful pre-print wipe. With ram_deposit=false the box is left empty
    // for the wipe to fill. Body real-layer TCs (skip_ramming=false) keep full ramming.
    // Inert on stock: m_active_tool_change->skip_ramming is false for every non-NeoTower TC.
    //
    // NEOTKO_NEOTOWER_TAG s310 — neotower_no_ramming: the same gate, print-wide.
    // The user-visible problem it solves: switching ramming OFF in the filament profile
    // also kills the travel (do_ramming guards both the travel in here and the travel out
    // at the end of this function), so the toolchange fires wherever the nozzle happened
    // to be — over the part. With this option the visit is FORCED (do_ramming true even
    // when the filament profile has ramming off) and only the deposit is zeroed.
    const bool ram_deposit  = filament_ramming && !m_neo_no_ramming &&
                              !(m_active_tool_change != nullptr && m_active_tool_change->skip_ramming);
    const bool do_ramming   = filament_ramming || m_neo_no_ramming;

    if (do_ramming) {
        writer.travel(ramming_start_pos); // move to starting position
        // NEOTKO_NEOTOWER_TAG s310 — the pressure-advance override and the cold-ramming
        // temperature drop belong to the DEPOSIT, not to the visit: keep them on the stock
        // predicate so enabling neotower_no_ramming never emits gcode that was not emitted
        // before (there is no matching re-enable for the linear-advance override in here).
        if (filament_ramming) {
            if (!m_is_mk4mmu3 && change_pressure) {
                writer.disable_linear_advance_value(m_change_pressure_value);
                pressure_advance_changed = true;
            }

            if (cold_ramming)
                writer.set_extruder_temp(old_temperature - 20);
        }
    } else
        writer.set_position(ramming_start_pos);

    // if the ending point of the ram would end up in mid air, align it with the end of the wipe tower:
    // NEOTKO_MPSCHEDULER_TAG s79b — gated by ram_deposit: the alignment extrude is part
    // of the ramming deposit, skipped together with it on skip_ramming TCs.
    if (ram_deposit &&
        (m_layer_info > m_plan.begin() && m_layer_info < m_plan.end() && (m_layer_info - 1 != m_plan.begin() || !m_adhesion))) {
        // this is y of the center of previous sparse infill border
        float sparse_beginning_y = 0.f;
        if (m_current_shape == SHAPE_REVERSED)
            sparse_beginning_y += ((m_layer_info - 1)->depth - (m_layer_info - 1)->toolchanges_depth()) -
                                  ((m_layer_info)->depth - (m_layer_info)->toolchanges_depth());
        else
            sparse_beginning_y += (m_layer_info - 1)->toolchanges_depth() + m_perimeter_width;

        if (m_active_tool_change != nullptr) {
            float ramming_end_y = cumulative_toolchange_depth_before(m_active_tool_change) + m_active_tool_change->ramming_depth;
            ramming_end_y -= (y_step / m_extra_spacing_ramming - line_width) / 2.f; // center of final ramming line

            if ((m_current_shape == SHAPE_REVERSED && ramming_end_y < sparse_beginning_y - 0.5f * m_perimeter_width) ||
                (m_current_shape == SHAPE_NORMAL && ramming_end_y > sparse_beginning_y + 0.5f * m_perimeter_width)) {
                writer.extrude(xl + m_active_tool_change->first_wipe_line - 1.f * line_width, writer.y());
                remaining -= m_active_tool_change->first_wipe_line - 1.f * line_width;
            }
        }
    }

    if (m_is_mk4mmu3) {
        writer.switch_filament_monitoring(false);
        writer.wait(1.5f);
    }

    bool is_over_tower_height = false;
    if (m_plan.size() > 0 && m_num_layer_changes == m_plan.size()) {
        is_over_tower_height = true;
    }

    // now the ramming itself:
    // NEOTKO_MPSCHEDULER_TAG s79b — gated by ram_deposit (skip the deposit on skip_ramming TCs).
    while (ram_deposit && i < m_filpar[m_current_tool].ramming_speed.size() && !is_over_tower_height) {
        // The time step is different for SEMM ramming and the MM ramming. See comments in set_extruder() for details.
        const float time_step = m_semm ? 0.25f : m_filpar[m_current_tool].multitool_ramming_time;

        // NEOTKO_NEOTOWER_TAG s104 — adaptive-height floor, ramming side (twin of the
        // plan_toolchange depth floor): the ramming_depth was reserved with
        // height_for_depth = max(h, 0.04); emitting the ram length at the REAL sub-0.04
        // height makes it up to ~4x longer (feedrate ~4x faster) → the ram walks past
        // its reserved depth and out of the tower. E is volumetric (height-independent),
        // so flooring only the length keeps the deposited volume exact. No-op for h ≥ 0.04.
        const float x    = volume_to_length(m_filpar[m_current_tool].ramming_speed[i] * time_step, line_width, std::max(m_layer_height, 0.04f));
        const float e    = m_filpar[m_current_tool].ramming_speed[i] * time_step / filament_area(); // transform volume per sec to E move;
        const float dist = std::min(x - e_done, remaining);
        const float actual_time = dist / x * time_step;
        writer.ram(writer.x(), writer.x() + (m_left_to_right ? 1.f : -1.f) * dist, 0.f, 0.f, e * (dist / x), dist / (actual_time / 60.f));
        remaining -= dist;

        if (remaining < WT_EPSILON) { // we reached a turning point
            writer.travel(writer.x(), writer.y() + y_step, 7200);
            m_left_to_right = !m_left_to_right;
            remaining       = xr - xl;
        }
        e_done += dist;                // subtract what was actually done
        if (e_done > x - WT_EPSILON) { // current segment finished
            ++i;
            e_done = 0;
        }
    }
    Vec2f end_of_ramming(writer.x(), writer.y());
    writer.change_analyzer_line_width(m_perimeter_width); // so the next lines are not affected by ramming_line_width_multiplier

    // Retraction:
    if (m_enable_filament_ramming)
        writer.append("; Ramming start\n");

    float old_x         = writer.x();
    float turning_point = (!m_left_to_right ? xl : xr);
    if (m_enable_filament_ramming && m_semm && (m_cooling_tube_retraction != 0 || m_cooling_tube_length != 0)) {
        writer.append("; Retract(unload)\n");
        float total_retraction_distance = m_cooling_tube_retraction + m_cooling_tube_length / 2.f -
                                          15.f; // the 15mm is reserved for the first part after ramming
        writer.suppress_preview()
            .retract(15.f, m_filpar[m_current_tool].unloading_speed_start * 60.f) // feedrate 5000mm/min = 83mm/s
            .retract(0.70f * total_retraction_distance, 1.0f * m_filpar[m_current_tool].unloading_speed * 60.f)
            .retract(0.20f * total_retraction_distance, 0.5f * m_filpar[m_current_tool].unloading_speed * 60.f)
            .retract(0.10f * total_retraction_distance, 0.3f * m_filpar[m_current_tool].unloading_speed * 60.f)
            .resume_preview();
    }

    const int& number_of_cooling_moves = m_filpar[m_current_tool].cooling_moves;
    const bool cooling_will_happen     = m_enable_filament_ramming && m_semm && number_of_cooling_moves > 0 && m_cooling_tube_length != 0;
    bool       change_temp_later       = false;

    // Wipe tower should only change temperature with single extruder MM. Otherwise, all temperatures should
    // be already set and there is no need to change anything. Also, the temperature could be changed
    // for wrong extruder.
    if (m_semm) {
        if (new_temperature != 0 &&
            (new_temperature != m_old_temperature || is_first_layer() || cold_ramming)) { // Set the extruder temperature, but don't wait.
            // If the required temperature is the same as last time, don't emit the M104 again (if user adjusted the value, it would be
            // reset) However, always change temperatures on the first layer (this is to avoid issues with priming lines turned off).
            if (cold_ramming && cooling_will_happen)
                change_temp_later = true;
            else
                writer.set_extruder_temp(new_temperature, false);
            m_old_temperature = new_temperature;
        }
    }

    // Cooling:
    if (cooling_will_happen) {
        writer.append("; Cooling\n");
        const float& initial_speed = m_filpar[m_current_tool].cooling_initial_speed;
        const float& final_speed   = m_filpar[m_current_tool].cooling_final_speed;

        float speed_inc = (final_speed - initial_speed) / (2.f * number_of_cooling_moves - 1.f);

        if (m_is_mk4mmu3 && change_pressure) {
            writer.disable_linear_advance_value(m_change_pressure_value);
            pressure_advance_changed = true;
        }

        writer.suppress_preview().travel(writer.x(), writer.y() + y_step);
        old_x                 = writer.x();
        turning_point         = xr - old_x > old_x - xl ? xr : xl;
        float stamping_dist_e = m_filpar[m_current_tool].filament_stamping_distance + m_cooling_tube_length / 2.f;

        for (int i = 0; i < number_of_cooling_moves; ++i) {
            // Stamping - happens after every cooling move except for the last one.
            if (i > 0 && m_filpar[m_current_tool].filament_stamping_distance != 0) {
                // Stamping turning point shall be no farther than 20mm from the current nozzle position:
                float stamping_turning_point = std::clamp(old_x + 20.f * (turning_point - old_x > 0.f ? 1.f : -1.f), xl, xr);

                // Only last 5mm will be done with the fast x travel. The point is to spread possible blobs
                // along the whole wipe tower.
                if (stamping_dist_e > 5) {
                    float cent = writer.x();
                    writer.load_move_x_advanced(stamping_turning_point, (stamping_dist_e - 5),
                                                m_filpar[m_current_tool].filament_stamping_loading_speed, 200);
                    writer.load_move_x_advanced(cent, 5, m_filpar[m_current_tool].filament_stamping_loading_speed, m_travel_speed);
                    writer.travel(cent, writer.y());
                } else
                    writer.load_move_x_advanced_there_and_back(stamping_turning_point, stamping_dist_e,
                                                               m_filpar[m_current_tool].filament_stamping_loading_speed, m_travel_speed);

                // Retract while the print head is stationary, so if there is a blob, it is not dragged along.
                writer.retract(stamping_dist_e, m_filpar[m_current_tool].unloading_speed * 60.f);
            }

            if (i == number_of_cooling_moves - 1 && change_temp_later) {
                // If cold_ramming, the temperature change should be done before the last cooling move.
                writer.set_extruder_temp(new_temperature, false);
            }

            float speed = initial_speed + speed_inc * 2 * i;
            writer.load_move_x_advanced(turning_point, m_cooling_tube_length, speed);
            speed += speed_inc;
            writer.load_move_x_advanced(old_x, -m_cooling_tube_length, speed);
        }
    }

    if (m_enable_filament_ramming && m_semm) {
        writer.append("; Cooling park\n");
        // let's wait is necessary:
        writer.wait(m_filpar[m_current_tool].delay);
        // we should be at the beginning of the cooling tube again - let's move to parking position:
        const auto _e = -m_cooling_tube_length / 2.f + m_parking_pos_retraction - m_cooling_tube_retraction;
        if (_e != 0.f)
            writer.retract(_e, 2000);
    }

    if (m_enable_filament_ramming)
        writer.append("; Ramming end\n");
    if (pressure_advance_changed)
        writer.disable_linear_advance_value(restore_pressure_advance);

    // this is to align ramming and future wiping extrusions, so the future y-steps can be uniform from the start:
    // the perimeter_width will later be subtracted, it is there to not load while moving over just extruded material
    Vec2f pos = Vec2f(end_of_ramming.x(),
        end_of_ramming.y() + (y_step / m_extra_spacing_ramming - m_perimeter_width) / 2.f + m_perimeter_width);
    if (do_ramming)
        writer.travel(pos, 2400.f);
    else
        writer.set_position(pos);

    writer.resume_preview().flush_planner_queue();
}

// Change the tool, set a speed override for soluble and flex materials.
void NeoWipeTower::toolchange_Change(NeoWipeTowerWriter& writer, const size_t new_tool, const std::string& new_material)
{
    // Ask the writer about how much of the old filament we consumed:
    if (m_current_tool < m_used_filament_length.size())
        m_used_filament_length[m_current_tool] += writer.get_and_reset_used_filament_length();

    // This is where we want to place the custom gcodes. We will use placeholders for this.
    // These will be substituted by the actual gcodes when the gcode is generated.
    // writer.append("[end_filament_gcode]\n");
    writer.append("[change_filament_gcode]\n");

    if (m_is_mk4mmu3)
        writer.switch_filament_monitoring(true);

    Vec2f current_pos = writer.pos_rotated();
    float box_edge_x = m_perimeter_width / 2.f;
    float gap_y      = 0.f;

    // Always compute gap Y to position nozzle at ramming-wipe boundary, even without gap wall
    float ramming_depth = 0.f;
    if (m_layer_info != m_plan.end()) {
        for (const auto& b : m_layer_info->tool_changes) {
            if (b.new_tool == new_tool) {
                ramming_depth = b.ramming_depth;
                break;
            }
        }
    }

    float gap_x      = (predict_ramming_end_x((int) m_current_tool, m_layer_height) < m_wipe_tower_width / 2.f) ? 0.f : m_wipe_tower_width;
    float ramming_lw = neotko_ram_base_width(size_t(m_current_tool)) * m_filpar[m_current_tool].ramming_line_width_multiplicator;
    gap_y            = m_depth_traversed + ramming_depth + ramming_lw / 2.f;
    box_edge_x       = (gap_x == 0.f) ? ramming_lw / 2.f : m_wipe_tower_width - ramming_lw / 2.f;

    if (m_use_gap_wall && !writer.get_is_prime()) {
        float margin         = 5.f * m_perimeter_width;
        float rib_protrusion = (m_wall_type == (int) wtwRib) ? m_rib_width / 2.f : 0.f;
        float outer_dist     = margin + rib_protrusion + m_wipe_tower_brim_width;
        float wall_outer_x   = (gap_x == 0.f) ? -outer_dist : m_wipe_tower_width + outer_dist;

        current_pos = writer.rotate(Vec2f(wall_outer_x, gap_y + m_perimeter_width / 2.f));

        // Travel to where we assume we are. Custom toolchange or some special T code handling (parking extruder etc)
        // gcode could have left the extruder somewhere, we cannot just start extruding. We should also inform the
        // postprocessor that we absolutely want to have this in the gcode, even if it thought it is the same as before.
        writer
            .feedrate(m_travel_speed * 60.f) // see https://github.com/prusa3d/PrusaSlicer/issues/5483
            .append(std::string("G1 X") + Slic3r::float_to_string_decimal_point(current_pos.x()) + " Y" +
                    Slic3r::float_to_string_decimal_point(current_pos.y()) + never_skip_tag() + "\n");

        // Gap travel: through gap into cleaning_box edge before Load
        writer.travel(box_edge_x, gap_y + m_perimeter_width / 2.f);
    } 
    else {
        writer
            .feedrate(m_travel_speed * 60.f)
            .append(std::string("G1 X") + Slic3r::float_to_string_decimal_point(current_pos.x()) + " Y" +
                Slic3r::float_to_string_decimal_point(current_pos.y()) + never_skip_tag() + "\n");
    }

    writer.append("[deretraction_from_wipe_tower_generator]");

    // The toolchange Tn command will be inserted later, only in case that the user does
    // not provide a custom toolchange gcode.
    writer.set_tool(new_tool); // This outputs nothing, the writer just needs to know the tool has changed.
                               // writer.append("[filament_start_gcode]\n");

    writer.flush_planner_queue();
    m_current_tool = new_tool;
}

void NeoWipeTower::toolchange_Load(NeoWipeTowerWriter& writer, const WipeTower::box_coordinates& cleaning_box)
{
    if (m_semm && m_enable_filament_ramming && (m_parking_pos_retraction != 0 || m_extra_loading_move != 0)) {
        float xl   = cleaning_box.ld.x() + m_perimeter_width * 0.75f;
        float xr   = cleaning_box.rd.x() - m_perimeter_width * 0.75f;
        float oldx = writer.x(); // the nozzle is in place to do the first wiping moves, we will remember the position

        // Load the filament while moving left / right, so the excess material will not create a blob at a single position.
        float turning_point = (oldx - xl < xr - oldx ? xr : xl);
        float edist         = m_parking_pos_retraction + m_extra_loading_move;

        writer.append("; CP TOOLCHANGE LOAD\n")
            .suppress_preview()
            .load(0.2f * edist, 60.f * m_filpar[m_current_tool].loading_speed_start)
            .load_move_x_advanced(turning_point, 0.7f * edist, m_filpar[m_current_tool].loading_speed) // Fast phase
            .load_move_x_advanced(oldx, 0.1f * edist, 0.1f * m_filpar[m_current_tool].loading_speed)   // Super slow*/

            .travel(oldx, writer.y()) // in case last move was shortened to limit x feedrate
            .resume_preview();

        // Reset the extruder current to the normal value.
        if (m_set_extruder_trimpot)
            writer.set_extruder_trimpot(550);
    }
}

// Wipe the newly loaded filament until the end of the assigned wipe area.
void NeoWipeTower::toolchange_Wipe(NeoWipeTowerWriter& writer, const WipeTower::box_coordinates& cleaning_box, float wipe_volume)
{
    // NEOTKO_VNOZZLE_TAG — virtual nozzles: the purge of a tool narrower than the tower's line is
    // laid with ITS OWN line (1.25 x its nozzle): same volume, same band depth (depth ~ volume /
    // (width of the box x layer height)), just more and finer lines. The structure keeps the wide
    // line. Restored on every exit. Off, or the tool is not narrower => stock.
    struct VnWidthGuard {
        float& pw; float& ef; float pw0, ef0;
        ~VnWidthGuard() { pw = pw0; ef = ef0; }
    } _vn_guard{ m_perimeter_width, m_extrusion_flow, m_perimeter_width, m_extrusion_flow };
    if (m_neotko_vn && m_current_tool < m_filpar.size()) {
        const float w_tool = std::min(m_filpar[m_current_tool].nozzle_diameter * Narrow_Line_Ratio, m_perimeter_width);
        if (w_tool > 0.f && w_tool < m_perimeter_width - WT_EPSILON) {
            m_perimeter_width = w_tool;
            m_extrusion_flow  = extrusion_flow(m_layer_height);
        }
    }
    // Increase flow on first layer, slow down print.
    writer.set_extrusion_flow(m_extrusion_flow * (is_first_layer() ? 1.18f : 1.f)).append("; CP TOOLCHANGE WIPE\n");
    const float& xl = cleaning_box.ld.x();
    const float& xr = cleaning_box.rd.x();

    // NEOTKO_NEOTOWER_TAG s104 — F1 purge compaction: read back the flow multiplier
    // this toolchange was PLANNED with (see plan_toolchange). E per mm scales by mult,
    // swept length divides by mult → deposited volume is bit-identical to stock; only
    // the band depth shrinks. Inert on stock (flow_mult==1 for every non-NeoTower TC).
    const float _neo_mult = (m_active_tool_change != nullptr) ? m_active_tool_change->flow_mult : 1.f;

    // NEOTKO_NEOTOWER_TAG s117 — box-in-drawer WIPE gap (DRAWER INVARIANT), companion
    // to the finish_layer wall boost (_bd_wall_mult). The wall ring reaches down to the
    // previous REAL plane; the wipe rasters must too, or they float over the step.
    // INVARIANT: a wipe box lives inside ONE drawer (one real layer) — gap measured to
    // the immediately-previous real plane only (walk back skipping synthetic shells),
    // clamped to 5x. Inert on stock (requires a synthetic entry below).
    float _bd_wipe_gap  = 0.f;
    float _bd_wipe_mult = 1.f;
    if (m_layer_info != m_plan.end() && m_layer_info != m_plan.begin()
        && (m_layer_info - 1)->is_synthetic && m_layer_height > WT_EPSILON) {
        auto _prev_real = m_layer_info - 1;
        while (_prev_real != m_plan.begin() && _prev_real->is_synthetic)
            --_prev_real;
        if (!_prev_real->is_synthetic) {
            _bd_wipe_gap      = m_layer_info->z - _prev_real->z;
            const float _mult = _bd_wipe_gap / m_layer_height;
            if (_mult > 1.01f)
                _bd_wipe_mult = std::min(_mult, 5.f);
        }
    }
    // s117-dbg — WIPE_COVERAGE: per-wipe vertical ledger, mirror of WALL_COVERAGE.
    {
        // NEOTKO_NEODEBUG_CONSOLE_TAG s285 — was a static getenv latch of its own, which
        // meant the console could neither pause nor switch this site. Two atomics.
        const bool _wt_dbgw = NeoDebug::enabled(NeoDebug::WIPETOWER);
        if (_wt_dbgw && m_layer_info != m_plan.end()) {
            std::ofstream _wt_logw(NeoDebug::log_path(NeoDebug::WIPETOWER), std::ios::app);
            const float _h_nom = std::max(m_layer_height, 0.04f);
            _wt_logw << "[NEOTOWER] WIPE_COVERAGE"
                     << " z=" << m_layer_info->z
                     << " lh=" << m_layer_height
                     << " tool=T" << m_current_tool
                     << " drawer_gap=" << _bd_wipe_gap
                     << " wipe_mult=" << _bd_wipe_mult
                     << " h_nominal=" << _h_nom
                     << " h_emitted=" << (_bd_wipe_mult > 1.f ? _bd_wipe_mult * m_layer_height : _h_nom)
                     << " synth_prev=" << (int)(m_layer_info != m_plan.begin() && (m_layer_info - 1)->is_synthetic)
                     << (_bd_wipe_gap > 1e-3f && _bd_wipe_mult <= 1.f ? " [WIPE_FLOATS]" : "")
                     << "\n";
            _wt_logw.flush();
        }
    }

    // NEOTKO_NEOTOWER_TAG s104/s78 — adaptive-height floor. plan_toolchange reserves
    // depth with height_for_depth = max(h, 0.04); emit the wipe at the same floored
    // height so reserve == emission (sweep an h=0.04 purge length at an 0.04 bead's
    // flow → deposited volume unchanged). No-op for heights ≥ 0.04 (every stock layer).
    const float _h_wipe     = std::max(m_layer_height, 0.04f);
    const float _flow_wipe  = (_h_wipe > m_layer_height + WT_EPSILON) ? extrusion_flow(_h_wipe) : m_extrusion_flow;

    // NEOTKO_NEOTOWER_TAG s117 — box-in-drawer wipe anchoring: boost the wipe FLOW
    // (not the raster path) so each box fills its drawer down to the real plane below,
    // same mechanism the wall uses. _neo_mult (depth compaction) and _bd_wipe_mult
    // (vertical fill) are orthogonal. No-op (mult=1) on stock.
    writer.set_extrusion_flow(_flow_wipe * m_extra_flow * _neo_mult * _bd_wipe_mult);
    if (_bd_wipe_mult > 1.f)
        writer.append(std::string(";") + GCodeProcessor::reserved_tag(GCodeProcessor::ETags::Height)
                      + float_to_string_decimal_point(_bd_wipe_mult * m_layer_height) + "\n");
    const float line_width = m_perimeter_width * m_extra_flow;
    writer.change_analyzer_line_width(line_width * _neo_mult);

    // Variables x_to_wipe and traversed_x are here to be able to make sure it always wipes at least
    //   the ordered volume, even if it means violating the box. This can later be removed and simply
    // wipe until the end of the assigned area.

    float x_to_wipe = volume_to_length(wipe_volume, m_perimeter_width, _h_wipe) / (m_extra_flow * _neo_mult);
    float dy        = (is_first_layer() ? m_extra_flow : m_extra_spacing_wipe) *
               m_perimeter_width; // Don't use the extra spacing for the first layer, but do use the spacing resulting from increased flow.
    // All the calculations in all other places take the spacing into account for all the layers.

    // NEOTKO_NEOTOWER_TAG s136-dbg — purge-truncation ledger (debug-first, NO behavior change).
    // Proves whether a wipe box ran out of DEPTH before depositing the ordered volume:
    // the box-full break (~line 2288) fires BEFORE the volume-satisfied break (~2293), so a
    // box that is too shallow for the ordered volume truncates the purge (the carolina-ibiza
    // #18 ColorStitch case: real-event slot_height = nominal 0.2 → shallow box → 4 passes).
    // Gated by ORCA_DEBUG_WIPETOWER / ORCA_DEBUG_ALL; emits to /tmp/neotko_wipetower.log.
    // NEOTKO_NEODEBUG_CONSOLE_TAG s285 — was a static getenv latch of its own, which
        // meant the console could neither pause nor switch this site. Two atomics.
        const bool _wt_dbgtr = NeoDebug::enabled(NeoDebug::WIPETOWER);
    const float _tr_box_depth = cleaning_box.lu.y() - cleaning_box.ld.y();
    const float _tr_x_ordered = x_to_wipe; // length still in mm before the loop consumes it
    int         _tr_exit      = 0;         // 1 = box-full (truncated), 2 = volume satisfied
    int         _tr_lines     = 0;

    // If spare layers are excluded->if 1 or less toolchange has been done, it must be sill the first layer, too.So slow down.
    const float target_speed = is_first_layer() || (m_num_tool_changes <= 1 && m_no_sparse_layers) ?
                                   m_first_layer_speed * 60.f :
                                   std::min(m_wipe_tower_max_purge_speed * 60.f, m_infill_speed * 60.f);
    float       wipe_speed   = 0.33f * target_speed;

    // if there is less than 2.5*line_width to the edge, advance straightaway (there is likely a blob anyway)
    if ((m_left_to_right ? xr - writer.x() : writer.x() - xl) < 2.5f * line_width) {
        writer.travel((m_left_to_right ? xr - line_width : xl + line_width), writer.y() + dy);
        m_left_to_right = !m_left_to_right;
    }

    float retract_length = m_filpar[m_current_tool].retract_length;
    float retract_speed  = m_filpar[m_current_tool].retract_speed * 60;

    // now the wiping itself:
    for (int i = 0; true; ++i) {
        if (i != 0) {
            if (wipe_speed < 0.34f * target_speed)
                wipe_speed = 0.375f * target_speed;
            else if (wipe_speed < 0.377 * target_speed)
                wipe_speed = 0.458f * target_speed;
            else if (wipe_speed < 0.46f * target_speed)
                wipe_speed = 0.875f * target_speed;
            else
                wipe_speed = std::min(target_speed, wipe_speed + 50.f);
        }

        float traversed_x = writer.x();
        if (i == 0 && !writer.get_is_prime())
        {
            if (m_use_gap_wall) {
                float ironing_length = 3.;
                if (m_left_to_right)
                {
                    float dx = xr - writer.pos().x();
                    if (abs(dx) < ironing_length)
                        ironing_length = abs(dx);
                    writer.extrude(writer.x() + ironing_length, writer.y(), wipe_speed);
                    writer.retract(retract_length, retract_speed);
                    writer.travel(writer.x() - 1.5 * ironing_length, writer.y(), 600.);
                    writer.travel(writer.x() + 0.5f * ironing_length, writer.y(), 240.);
                    Vec2f pos{writer.x() + 1.f * ironing_length, writer.y()};
                    writer.spiral_flat_ironing(writer.pos(), m_filpar[m_current_tool].flat_iron_area, m_perimeter_width, flat_iron_speed);
                    writer.travel(pos, wipe_speed);
                    writer.retract(-retract_length, retract_speed);
                    writer.extrude(xr - m_perimeter_width / 2.f, writer.y(), wipe_speed);
                }
                else
                {
                    float dx = xl - writer.pos().x();
                    if (abs(dx) < ironing_length)
                        ironing_length = abs(dx);
                    writer.extrude(writer.x() - ironing_length, writer.y(), wipe_speed);
                    writer.retract(retract_length, retract_speed);
                    writer.travel(writer.x() + 1.5 * ironing_length, writer.y(), 600.);
                    writer.travel(writer.x() - 0.5f * ironing_length, writer.y(), 240.);
                    Vec2f pos{writer.x() - 1.0f * ironing_length, writer.y()};
                    writer.spiral_flat_ironing(writer.pos(), m_filpar[m_current_tool].flat_iron_area, m_perimeter_width, flat_iron_speed);
                    writer.travel(pos, wipe_speed);
                    writer.retract(-retract_length, retract_speed);
                    writer.extrude(xl + m_perimeter_width / 2.f, writer.y(), wipe_speed);
                }
            } else {
                if (m_left_to_right)
                    writer.extrude(xr - m_perimeter_width / 2.f, writer.y(), wipe_speed);
                else
                    writer.extrude(xl + m_perimeter_width / 2.f, writer.y(), wipe_speed);
            }
        }
        else
        {
            if (m_left_to_right)
                writer.extrude(xr - m_perimeter_width / 2.f, writer.y(), wipe_speed);
            else
                writer.extrude(xl + m_perimeter_width / 2.f, writer.y(), wipe_speed);
        }

        if (writer.y() + float(EPSILON) > cleaning_box.lu.y() - 0.5f * line_width) {
            _tr_exit = 1; _tr_lines = i; // NEOTKO_NEOTOWER_TAG s136-dbg — box-full (may truncate)
            break; // in case next line would not fit
        }

        traversed_x -= writer.x();
        x_to_wipe -= std::abs(traversed_x);
        if (x_to_wipe < WT_EPSILON) {
            _tr_exit = 2; _tr_lines = i; // NEOTKO_NEOTOWER_TAG s136-dbg — ordered volume satisfied
            break;
        }
        // stepping to the next line:
        writer.extrude(writer.x(), writer.y() + dy);
        m_left_to_right = !m_left_to_right;
    }

    // NEOTKO_NEOTOWER_TAG s136-dbg — emit the purge-truncation ledger for this toolchange.
    if (_wt_dbgtr && m_layer_info != m_plan.end()) {
        std::ofstream _wt_logtr(NeoDebug::log_path(NeoDebug::WIPETOWER), std::ios::app);
        const bool _under = (_tr_exit == 1 && x_to_wipe > WT_EPSILON);
        _wt_logtr << "[NEOTOWER] PURGE_TRUNC"
                  << " z="          << m_layer_info->z
                  << " lh="         << m_layer_height
                  << " h_wipe="     << _h_wipe
                  << " tool=T"      << m_current_tool
                  << " vol_ordered="<< wipe_volume
                  << " len_ordered="<< _tr_x_ordered
                  << " len_residual="<< x_to_wipe          // >0 with BOX_FULL == material NOT purged
                  << " box_depth="  << _tr_box_depth
                  << " neo_mult="   << _neo_mult
                  << " wipe_mult="  << _bd_wipe_mult
                  << " lines="      << (_tr_exit == 0 ? -1 : _tr_lines + 1)
                  << " exit="       << (_tr_exit == 1 ? "BOX_FULL" : _tr_exit == 2 ? "VOL_OK" : "loop_end")
                  << (_under ? " [UNDER_PURGE]" : "")
                  << "\n";
        _wt_logtr.flush();
    }

    // We may be going back to the model - wipe the nozzle. If this is followed
    // by finish_layer, this wipe path will be overwritten.
    writer.add_wipe_point(writer.x(), writer.y())
          .add_wipe_point(writer.x(), writer.y() - dy)
          .add_wipe_point(! m_left_to_right ? m_wipe_tower_width : 0.f, writer.y() - dy);

    if (m_layer_info != m_plan.end()) {
        size_t final_tool_on_layer = m_current_tool;
        if (!m_layer_info->tool_changes.empty())
            final_tool_on_layer = m_layer_info->tool_changes.back().new_tool;
        else if (!m_layer_info->local_z_tool_changes.empty())
            final_tool_on_layer = m_layer_info->local_z_tool_changes.back().new_tool;

        if (m_current_tool != final_tool_on_layer)
            m_left_to_right = !m_left_to_right;
    }

    writer.set_extrusion_flow(m_extrusion_flow); // Reset the extrusion flow.
    writer.change_analyzer_line_width(m_perimeter_width);
}

WipeTower::ToolChangeResult NeoWipeTower::finish_layer()
{
    assert(!this->layer_finished());
    m_current_layer_finished = true;

    size_t old_tool = m_current_tool;

    NeoWipeTowerWriter writer(m_layer_height, m_perimeter_width, m_gcode_flavor, m_filpar, m_enable_arc_fitting, m_printer_model);
    writer.set_extrusion_flow(m_extrusion_flow)
        .set_z(m_z_pos)
        .set_initial_tool(m_current_tool)
        .set_y_shift(m_y_shift - (m_current_shape == SHAPE_REVERSED ? m_layer_info->toolchanges_depth() : 0.f));

    writer.append(";" + GCodeProcessor::reserved_tag(GCodeProcessor::ETags::Wipe_Tower_Start) + "\n");

    // Slow down on the 1st layer.
    // If spare layers are excluded -> if 1 or less toolchange has been done, it must be still the first layer, too. So slow down.
    bool  first_layer   = is_first_layer() || (m_num_tool_changes <= 1 && m_no_sparse_layers);
    float feedrate      = first_layer ? m_first_layer_speed * 60.f : std::min(m_wipe_tower_max_purge_speed * 60.f, m_infill_speed * 60.f);
    float reserve_depth = m_layer_info->local_z_reserve_depth();
    float current_depth = std::max(0.f, m_layer_info->depth - m_layer_info->toolchanges_depth() - reserve_depth);
    float fill_depth    = std::max(0.f, current_depth - m_perimeter_width);
    // NEOTKO_NEOTOWER_TAG s103-bd — synthetic entries keep the original (config)
    // box: 1 extra bead of X-inset inside the grown drawer, so their grid never
    // touches the canonical wall channel. Real entries use the full drawer.
    const float _bd_inset_fi = (m_layer_info != m_plan.end() && m_layer_info->is_synthetic)
                               ? m_perimeter_width : 0.f;
    WipeTower::box_coordinates fill_box(Vec2f(m_perimeter_width + _bd_inset_fi, m_layer_info->depth - fill_depth),
                                        m_wipe_tower_width - 2 * m_perimeter_width - 2.f * _bd_inset_fi, fill_depth);

    writer.set_initial_position((m_left_to_right ? fill_box.ru : fill_box.lu), // so there is never a diagonal travel
                                m_wipe_tower_width, m_wipe_tower_depth, m_internal_rotation);

    bool toolchanges_on_layer = m_layer_info->toolchanges_depth() > WT_EPSILON;

    // NEOTKO_NEOTOWER_TAG s101 — synthetic-sublayer detection (used by empty-grid
    // and brim guards below). NeoTower splits one real layer into N WipeTowerInfo
    // entries (sublayer gaps ~SUBLAYER_GAP = 2e-4 mm); finish_layer() runs per
    // entry → without a guard, the tower FRAME blocks (empty grid + brim chamfer)
    // would be emitted multiple times on the same physical layer at HEIGHT:layer_height
    // → over-extrusion. The canonical real-layer entry is always the last of its
    // sublayer group (gap to next plan entry ≥ NOMINAL_LH_MIN). Any earlier entry
    // with a tiny gap (< NOMINAL_LH_MIN) to its next neighbour is synthetic.
    // s102-e: the guard now suppresses the FULL structural set on synthetic
    // entries — empty grid, brim chamfer, inner sparse perimeter AND outer wall
    // (user-verified stacking: T0's partial frame at z=0.878 under T1's frame at
    // z=0.880). The wall polygon is still computed (extrude_perimeter=false) for
    // the post-brim wipe points. s102-g: the cone branch got the same flag — the
    // user's profile uses wtwCone, so the s102-e rib-only guard left one wall
    // rectangle per sub-entry (degenerate cone = rectangle, found via TCR dump).
    // NEOTKO_NEOTOWER_TAG s102 — the guard now reads the explicit per-entry flag
    // set by plan_toolchange() (NeoTower declares which entries are synthetic).
    // The old float-gap inference is kept BELOW for the diagnostic log only, so a
    // divergence between "declared" and "inferred" is visible during the transition.
    // NEOTKO_NEOTOWER_TAG s102-h — two-tier guard:
    //   _na_synth_any           any synthetic entry  → skip brim, excluded from dist_to_1st
    //   _na_skip_frame_synth_sub lámina entries only → ALSO skip wall + grid + sparse perimeter
    // Staircase entries (synthetic, not same-plane) keep wall+grid+perimeter: they
    // are distinct physical planes between real layers and their frame is the
    // structural shell supporting the gap purges (user-verified failure without
    // it: floating wipes between z=2.28 and z=2.48).
    const bool _na_synth_any = (m_layer_info != m_plan.end()) && m_layer_info->is_synthetic;
    bool _na_skip_frame_synth_sub = _na_synth_any && m_layer_info->is_same_plane;
    const bool _na_has_next = (m_layer_info != m_plan.end()) && (m_layer_info + 1 != m_plan.end());
    float _na_next_dz_dbg = -1.f;
    bool  _na_gap_heuristic_dbg = false;
    if (_na_has_next) {
        _na_next_dz_dbg = (m_layer_info + 1)->z - m_layer_info->z;
        if (_na_next_dz_dbg > 0.f && _na_next_dz_dbg < NeoTowerZ::NOMINAL_LH_MIN)
            _na_gap_heuristic_dbg = true;
    }
    // NEOTKO_NEOTOWER_TAG s101 — UNCONDITIONAL diagnostic log: every finish_layer
    // call dumps its state so we can see why the guard fires or not. Remove or
    // gate after the bug is understood.
    {
        // NEOTKO_NEOTOWER_TAG s102 — also honor ORCA_DEBUG_ALL (NeoDebug::enabled
        // accepts both; the s101 gate only checked the channel var, so slicing with
        // ORCA_DEBUG_ALL produced NT_LOG output but silenced this instrumentation).
        // NEOTKO_NEODEBUG_CONSOLE_TAG s285 — was a static getenv latch of its own, which
        // meant the console could neither pause nor switch this site. Two atomics.
        const bool _wt_dbg = NeoDebug::enabled(NeoDebug::WIPETOWER);
        if (_wt_dbg) {
            std::ofstream _wt_log(NeoDebug::log_path(NeoDebug::WIPETOWER), std::ios::app);
            const bool _at_end = (m_layer_info == m_plan.end());
            _wt_log << "[NEOTOWER] finish_layer ENTER"
                    << " idx=" << (_at_end ? -1 : (int)(m_layer_info - m_plan.begin()))
                    << " / " << m_plan.size()
                    << " z=" << (_at_end ? -1.f : m_layer_info->z)
                    << " height=" << (_at_end ? -1.f : m_layer_info->height)
                    << " has_next=" << _na_has_next
                    << " next_z=" << (_na_has_next ? (m_layer_info + 1)->z : -1.f)
                    << " next_dz=" << _na_next_dz_dbg
                    << " is_synthetic=" << (_at_end ? -1 : (int)m_layer_info->is_synthetic)
                    << " is_same_plane=" << (_at_end ? -1 : (int)m_layer_info->is_same_plane)
                    << " gap_heuristic=" << _na_gap_heuristic_dbg
                    << " synth_guard=" << _na_skip_frame_synth_sub
                    << " first_layer=" << first_layer
                    << " NOMINAL_LH_MIN=" << NeoTowerZ::NOMINAL_LH_MIN
                    << (!_at_end && (_na_gap_heuristic_dbg != m_layer_info->is_synthetic)
                        ? " *** FLAG_VS_GAP_DIVERGENCE ***" : "")
                    << "\n";
            _wt_log.flush();
        }
    }
    if (_na_skip_frame_synth_sub) {
        // NEOTKO_NEODEBUG_CONSOLE_TAG s285 — was a static getenv latch of its own, which
        // meant the console could neither pause nor switch this site. Two atomics.
        const bool _wt_dbg2 = NeoDebug::enabled(NeoDebug::WIPETOWER); // NEOTKO_NEOTOWER_TAG s102
        if (_wt_dbg2) {
            std::ofstream _wt_log2(NeoDebug::log_path(NeoDebug::WIPETOWER), std::ios::app);
            _wt_log2 << "[NEOTOWER] finish_layer SKIP_FRAME_SYNTH_SUB"
                     << " z=" << m_layer_info->z
                     << " next_z=" << (m_layer_info + 1)->z
                     << " dz=" << _na_next_dz_dbg
                     << " idx=" << (m_layer_info - m_plan.begin())
                     << " / " << m_plan.size()
                     << " (skips empty_grid + brim + sparse_perimeter + outer_wall)\n";
            _wt_log2.flush();
        }
    }

    // inner perimeter of the sparse section, if there is space for it:
    // NEOTKO_NEOTOWER_TAG s102-e — skipped on synthetic sub-entries (same physical
    // plane as the canonical entry; stacking it per-entry accumulates material in
    // the structural zone, see outer-wall note below).
    if (!_na_skip_frame_synth_sub && fill_box.ru.y() - fill_box.rd.y() > m_perimeter_width - WT_EPSILON)
        writer.rectangle(fill_box.ld, fill_box.rd.x() - fill_box.ld.x(), fill_box.ru.y() - fill_box.rd.y(), feedrate);

    // we are in one of the corners, travel to ld along the perimeter:
    if (writer.x() > fill_box.ld.x() + EPSILON)
        writer.travel(fill_box.ld.x(), writer.y());
    if (writer.y() > fill_box.ld.y() + EPSILON)
        writer.travel(writer.x(), fill_box.ld.y());

    // Extrude infill to support the material to be printed above.
    const float dy    = (fill_box.lu.y() - fill_box.ld.y() - m_perimeter_width);
    float       left  = fill_box.lu.x() + 2 * m_perimeter_width;
    float       right = fill_box.ru.x() - 2 * m_perimeter_width;
    // NEOTKO_NEOTOWER_TAG s101 — skip empty grid on synthetic sublayers
    // (see _na_skip_frame_synth_sub comment above).
    if (dy > m_perimeter_width && !_na_skip_frame_synth_sub) {
        writer.travel(fill_box.ld + Vec2f(m_perimeter_width * 2, 0.f))
            .append(";--------------------\n"
                    "; CP EMPTY GRID START\n")
            .comment_with_value(" layer #", m_num_layer_changes + 1);

        // Is there a soluble filament wiped/rammed at the next layer?
        // If so, the infill should not be sparse.
        bool solid_infill = m_layer_info + 1 == m_plan.end() ? false : layer_has_soluble_toolchange(*(m_layer_info + 1));
        solid_infill |= first_layer && m_adhesion;

        if (solid_infill) {
            float sparse_factor = 1.5f; // 1=solid, 2=every other line, etc.
            if (first_layer) {          // the infill should touch perimeters
                left -= m_perimeter_width;
                right += m_perimeter_width;
                sparse_factor = 1.f;
            }
            float y       = fill_box.ld.y() + m_perimeter_width;
            int   n       = dy / (m_perimeter_width * sparse_factor);
            float spacing = (dy - m_perimeter_width) / (n - 1);
            int   i       = 0;
            for (i = 0; i < n; ++i) {
                writer.extrude(writer.x(), y, feedrate).extrude(i % 2 ? left : right, y);
                y = y + spacing;
            }
            writer.extrude(writer.x(), fill_box.lu.y());
        } else {
            // Extrude an inverse U at the left of the region and the sparse infill.
            writer.extrude(fill_box.lu + Vec2f(m_perimeter_width * 2, 0.f), feedrate);

            const int   n  = 1 + int((right - left) / m_bridging);
            const float dx = (right - left) / n;
            for (int i = 1; i <= n; ++i) {
                float x = left + dx * i;
                writer.travel(x, writer.y());
                writer.extrude(x, i % 2 ? fill_box.rd.y() : fill_box.ru.y());
            }
        }

        writer.append("; CP EMPTY GRID END\n"
                      ";------------------\n\n\n\n\n\n\n");
    }

    const float spacing = m_perimeter_width - m_layer_height * float(1. - M_PI_4);
    feedrate = first_layer ? m_first_layer_speed * 60.f : std::min(m_wipe_tower_max_purge_speed * 60.f, m_perimeter_speed * 60.f);

    Polygon poly;
    // NEOTKO_NEOTOWER_TAG s103-bd — synthetic shells (staircase) draw their wall
    // ring on the ORIGINAL box, 1 bead inside the drawer: the canonical wall's
    // full-height channel stays free of synthetic material.
    const float _bd_x0 = _na_synth_any ? m_perimeter_width : 0.f;

    // NEOTKO_NEOTOWER_TAG s103-bd — full-height canonical wall.
    // A real entry that closes a synthetic window extrudes its wipes at the
    // delta-Z height (gap to the staircase plane below, s103) but its wall ring
    // has a RESERVED channel down to the previous real ring (box-in-drawer).
    // Boost the wall flow by full_gap/entry_height (same mechanism as
    // m_extra_flow in toolchange_Wipe) and tag the real height for the preview,
    // so the tower skin reads as one continuous full-height perimeter per real
    // layer. Restored right after the wall, before the brim block.
    float _bd_wall_mult = 1.f;
    float _bd_full_gap  = 0.f;
    if (!_na_synth_any && m_layer_info != m_plan.end() && m_layer_info != m_plan.begin()
        && (m_layer_info - 1)->is_synthetic && m_layer_height > WT_EPSILON) {
        auto _prev_real = m_layer_info - 1;
        while (_prev_real != m_plan.begin() && _prev_real->is_synthetic)
            --_prev_real;
        if (!_prev_real->is_synthetic) {
            _bd_full_gap      = m_layer_info->z - _prev_real->z;
            const float _mult = _bd_full_gap / m_layer_height;
            // NEOTKO_NEOTOWER_TAG s104 — CLAMP to the cap instead of rejecting.
            // With nominal 0.2 layers and the 0.04 height floor the COMMON case
            // is exactly 5.0, which fell outside the old `< 4` sanity window and
            // silently emitted a 0.04-flow ring across a 0.2 step → visible
            // perimeter gap (tetris02 print, first model to exercise this
            // branch). A clamped partial fill is always >= the unboosted ring.
            if (_mult > 1.01f)
                _bd_wall_mult = std::min(_mult, 5.f);
        }
    }
    if (_bd_wall_mult > 1.f) {
        writer.set_extrusion_flow(m_extrusion_flow * _bd_wall_mult);
        // s104 — tag the DEPOSITED thickness (mult x h), not the raw gap: they
        // match in the common case, but when the clamp kicks in (gap > 5x h)
        // the preview must show what was actually extruded.
        writer.append(std::string(";") + GCodeProcessor::reserved_tag(GCodeProcessor::ETags::Height)
                      + float_to_string_decimal_point(_bd_wall_mult * m_layer_height) + "\n");
    }

    // NEOTKO_NEOTOWER_TAG s115-dbg — WALL_COVERAGE: vertical coverage ledger.
    // One line per finish_layer tying the EMITTED wall height (with box-in-drawer
    // boost) and brim height to the air gap left below the previous REAL layer.
    // PERMANENT regression canary — these failures historically come back; do NOT
    // remove. GAP is the primary signal (measured from real z's, robust).
    {
        // NEOTKO_NEODEBUG_CONSOLE_TAG s285 — was a static getenv latch of its own, which
        // meant the console could neither pause nor switch this site. Two atomics.
        const bool _wt_dbgc = NeoDebug::enabled(NeoDebug::WIPETOWER);
        if (_wt_dbgc) {
            std::ofstream _wt_logc(NeoDebug::log_path(NeoDebug::WIPETOWER), std::ios::app);
            static float _cov_last_real_top = -1.f;
            const float _cov_z          = m_layer_info->z;
            const float _cov_wall_h     = _bd_wall_mult * m_layer_height;
            const float _cov_brim_h     = _bd_wall_mult * m_layer_height;
            const float _cov_wall_bot   = _cov_z - _cov_wall_h;
            const bool  _cov_synth_prev = (m_layer_info != m_plan.begin()
                                           && (m_layer_info - 1)->is_synthetic);
            // NEOTKO_NEOTOWER_TAG s239d — el canario estaba CIEGO en el caso que importa.
            // `GAP` se forzaba a 0 siempre que la entrada actual fuese sintética, sin mirar
            // la geometría — y las entradas sintéticas de tipo STAIRCASE sí dibujan muro
            // (ver el guard de dos niveles s102-h: sólo la lámina se salta el frame). Medido
            // en BT: 52 de 52 casos con wall_bottom > prev_real_top salieron GAP=0, o sea
            // el 100% de los huecos reales silenciados por la bandera. Es la misma bandera
            // que apaga `_bd_wall_mult` arriba, así que apagaba el arreglo Y el detector a
            // la vez. Ahora se mide SIEMPRE que haya referencia; quien no dibuja muro
            // (lámina) se marca aparte en vez de falsear el número.
            const float _cov_gap = (_cov_last_real_top >= 0.f)
                                   ? (_cov_wall_bot - _cov_last_real_top) : 0.f;
            // NEOTKO_NEOTOWER_TAG s240 — dos correcciones al canario, ninguna de gcode.
            //
            // (1) REFERENCIA. `GAP` se mide contra la última capa REAL, no contra la última
            //     que DEPOSITÓ. Entre dos capas reales puede haber varias entradas
            //     sintéticas que ya han rellenado el tramo, así que el hueco sale positivo
            //     cuando no hay hueco ninguno. Medido en BIGTEST: los 33 AIR_GAP de tipo
            //     STAIRCASE eran esto — 0 de ellos casaba con un hueco real del gcode.
            //     `GAP_DEP` usa la referencia buena; `GAP` se mantiene para no romper los
            //     greps viejos, pero el que hay que mirar es GAP_DEP.
            //
            // (2) ALCANCE. Esto corre dentro de generate(), o sea mide el PLAN. Y el plan
            //     puede estar perfecto mientras el gcode deja aire: en BIGTEST el plan cubre
            //     el eje Z sin un solo hueco y aun así faltan 0.257 mm de material, porque
            //     5 entradas planificadas no se despachan nunca. Este canario NO PUEDE ver
            //     eso por construcción. Quien juzga la cobertura real es V23, en
            //     finalize_shadow(). Se deja dicho en la propia línea para que nadie vuelva
            //     a concluir "el plan está bien, luego la torre está bien".
            static float _cov_last_dep_top = -1.f;
            const float _cov_gap_dep = (_cov_last_dep_top >= 0.f)
                                       ? (_cov_wall_bot - _cov_last_dep_top) : 0.f;
            _wt_logc << "[NEOTOWER] WALL_COVERAGE[PLAN]"
                     << " z=" << _cov_z
                     << " lh=" << m_layer_height
                     << " wall_mult=" << _bd_wall_mult
                     << " full_gap=" << _bd_full_gap
                     << " wall_h=" << _cov_wall_h
                     << " brim_h=" << _cov_brim_h
                     << " wall_bottom=" << _cov_wall_bot
                     << " prev_real_top=" << _cov_last_real_top
                     << " prev_dep_top=" << _cov_last_dep_top
                     << " GAP=" << _cov_gap
                     << " GAP_DEP=" << _cov_gap_dep
                     << " synth_prev=" << (int) _cov_synth_prev
                     << " na_synth_any=" << (int) _na_synth_any
                     << " first_layer=" << (int) first_layer
                     << (std::fabs(_cov_wall_h - _cov_brim_h) > 1e-4f ? " [WALL!=BRIM]" : "")
                     // s239d — distinguir quién dibuja muro: una lámina no lo dibuja, así que
                     // su "hueco" lo tapa la canónica del mismo plano y no es un fallo. La
                     // staircase SÍ dibuja muro: si ahí queda aire, es un hueco de verdad.
                     << (_na_skip_frame_synth_sub ? " [LAMINA:sin frame]"
                                                  : (_na_synth_any ? " [STAIRCASE:con frame]"
                                                                   : " [REAL]"))
                     << (_cov_gap_dep > 1e-3f ? " [AIR_GAP]" : "")
                     << (_cov_gap > 1e-3f && _cov_gap_dep <= 1e-3f
                            ? " [ya-cubierto-por-una-sintetica: GAP viejo era falso positivo]" : "")
                     << "  (mide el PLAN; la cobertura REAL la juzga V23)"
                     << "\n";
            _wt_logc.flush();
            if (first_layer) {                                   // reset per tower
                _cov_last_real_top = -1.f;
                _cov_last_dep_top  = -1.f;
            }
            if (!_na_synth_any)   _cov_last_real_top = _cov_z;   // advance real top
            // s240 — la lámina NO dibuja muro (guard de dos niveles s102-h), así que no
            // deposita en su banda y no debe adelantar la referencia; la staircase y la
            // capa real sí. Confundir estas dos es lo que producía los AIR_GAP fantasma.
            if (!_na_skip_frame_synth_sub)
                _cov_last_dep_top = std::max(_cov_last_dep_top, _cov_z);
        }
    }

    if (m_wall_type == (int) wtwCone) {
        WipeTower::box_coordinates wt_box(Vec2f(_bd_x0, (m_current_shape == SHAPE_REVERSED ? m_layer_info->toolchanges_depth() : 0.f)),
                                          m_wipe_tower_width - 2.f * _bd_x0, m_layer_info->depth + m_perimeter_width);
        // outer contour (always)
        bool infill_cone = first_layer && m_wipe_tower_width > 2 * spacing && m_wipe_tower_depth > 2 * spacing;
        std::vector<Vec2f> skip_points = get_wall_skip_points(m_layer_info - m_plan.begin());
        // NEOTKO_NEOTOWER_TAG s102-g — synthetic sub-entries get the polygon only
        // (extrude_perimeter=false): one wall rectangle was being stacked per
        // sub-entry. skip_points (Snapmaker) preserved.
        poly = generate_support_cone_wall(writer, wt_box, feedrate, infill_cone, spacing, skip_points,
                                          /*extrude_perimeter=*/!_na_skip_frame_synth_sub);
    } else {
        WipeTower::box_coordinates wt_box(Vec2f(_bd_x0, 0.f), m_wipe_tower_width - 2.f * _bd_x0 /* s103-bd */,
                                          m_layer_info->depth + m_perimeter_width);
        std::vector<Vec2f> skip_points = get_wall_skip_points(m_layer_info - m_plan.begin());
        // NEOTKO_NEOTOWER_TAG s102-e — synthetic sub-entries skip the OUTER WALL
        // extrusion too. extrude_perimeter=false still computes and returns the
        // wall polygon for the post-brim wipe points. skip_points (Snapmaker) preserved.
        poly = generate_support_rib_wall(writer, wt_box, feedrate, first_layer, m_wall_type == (int) wtwRib,
                                         /*extrude_perimeter=*/!_na_skip_frame_synth_sub, skip_points);
    }

    // NEOTKO_NEOTOWER_TAG s115 — WALL==BRIM: the box-in-drawer wall above bridges
    // the full real-layer gap (flow x _bd_wall_mult, height _bd_wall_mult*lh,
    // anchored at the last real plane). The brim ring belongs to the SAME bridged
    // layer, so it MUST share the boost — otherwise it deposits at nominal lh and
    // floats over the step. The flow/height restore is therefore DEFERRED to AFTER
    // the brim block (below), so the brim inherits the canonical wall's boost.

    // brim with chamfer (gradual layer-by-layer reduction)
    int loops_num = (m_wipe_tower_brim_width + spacing / 2.f) / spacing;

    // NEOTKO_NEOTOWER_TAG s102 — debug capture for the BRIM_DECISION log below.
    const int _na_dbg_loops_initial   = loops_num;
    int       _na_dbg_dist_to_1st    = -1;
    int       _na_dbg_chamfer_loops  = -1;
    int       _na_dbg_depth_changed  = -1;   // -1 = branch not reached

    // NEOTKO_NEOTOWER_TAG s101/s102-h — brim is skipped on ANY synthetic entry
    // (lámina or staircase): the chamfer belongs to the real layer only.
    if (_na_synth_any)
        loops_num = 0;

    // Apply brim logic based on chamfer setting
    if (m_wipe_tower_brim_width > 0 && !_na_synth_any) {
        if (first_layer) {
            // First layer: always print full brim (loops_num unchanged)
        } else if (m_prime_tower_brim_chamfer) {
            // Non-first layer + chamfer enabled: apply gradual reduction
            // NEOTKO_NEOTOWER_TAG s101/s102 — count REAL layers only (skip synthetic
            // NeoTower sublayer entries) via the explicit per-entry flag. Before this
            // fix, current_idx counted every plan entry → sublayers inflated
            // dist_to_1st → loops_num went negative → chamfer brim disappeared on the
            // canonical real-layer entry too. The chamfer must progress by real-layer
            // index, not raw plan index.
            size_t real_layers_seen = 0;
            if (m_first_layer_idx != size_t(-1) && m_first_layer_idx < m_plan.size()) {
                for (auto _it = m_plan.begin() + m_first_layer_idx; _it != m_layer_info; ++_it)
                    if (!_it->is_synthetic)
                        ++real_layers_seen;
            }
            int dist_to_1st = (int) real_layers_seen;
            _na_dbg_dist_to_1st = dist_to_1st; // NEOTKO_NEOTOWER_TAG s102

            // Validate m_first_layer_idx to prevent invalid index access
            if (m_first_layer_idx == size_t(-1) || m_first_layer_idx >= m_plan.size()) {
                // Invalid first layer index, don't print brim
                loops_num = 0;
            } else {
                // Stop print chamfer if depth changes
                bool depth_changed = (m_layer_info->depth != m_plan[m_first_layer_idx].depth);
                _na_dbg_depth_changed = depth_changed ? 1 : 0; // NEOTKO_NEOTOWER_TAG s102
                if (depth_changed) {
                    loops_num = 0;
                } else {
                    // Limit max chamfer width to configured value
                    int chamfer_loops_num = (int) (m_prime_tower_brim_chamfer_max_width / spacing);
                    _na_dbg_chamfer_loops = chamfer_loops_num; // NEOTKO_NEOTOWER_TAG s102
                    loops_num             = std::min(loops_num, chamfer_loops_num) - dist_to_1st;
                    // Ensure loops_num doesn't go negative
                    if (loops_num < 0)
                        loops_num = 0;
                }
            }
        } else {
            // Non-first layer + chamfer disabled: don't print brim (revert to original behavior)
            loops_num = 0;
        }
    }

    // NEOTKO_NEOTOWER_TAG s102 — BRIM_DECISION: one line per finish_layer call
    // showing exactly which branch decided the final loops_num.
    {
        // NEOTKO_NEODEBUG_CONSOLE_TAG s285 — was a static getenv latch of its own, which
        // meant the console could neither pause nor switch this site. Two atomics.
        const bool _wt_dbg3 = NeoDebug::enabled(NeoDebug::WIPETOWER);
        if (_wt_dbg3) {
            std::ofstream _wt_log3(NeoDebug::log_path(NeoDebug::WIPETOWER), std::ios::app);
            _wt_log3 << "[NEOTOWER] finish_layer BRIM_DECISION"
                     << " idx=" << (int)(m_layer_info - m_plan.begin())
                     << " z=" << m_layer_info->z
                     << " first_layer=" << first_layer
                     << " synth_guard=" << _na_skip_frame_synth_sub
                     << " brim_width=" << m_wipe_tower_brim_width
                     << " chamfer_en=" << m_prime_tower_brim_chamfer
                     << " loops_initial=" << _na_dbg_loops_initial
                     << " chamfer_loops=" << _na_dbg_chamfer_loops
                     << " dist_to_1st=" << _na_dbg_dist_to_1st
                     << " depth_changed=" << _na_dbg_depth_changed
                     << " layer_depth=" << m_layer_info->depth
                     << " first_depth=" << ((m_first_layer_idx != size_t(-1) && m_first_layer_idx < m_plan.size())
                                            ? m_plan[m_first_layer_idx].depth : -1.f)
                     << " loops_final=" << loops_num
                     << "\n";
            _wt_log3.flush();
        }
    }

    if (loops_num > 0) {
        writer.append("; WIPE_TOWER_BRIM_START\n");

        for (int i = 0; i < loops_num; ++i) {
            poly   = offset(poly, scale_(spacing)).front();
            m_outer_wall[m_z_pos].push_back(to_polyline(poly));
            int cp = poly.closest_point_index(Point::new_scale(writer.x(), writer.y()));
            writer.travel(unscale(poly.points[cp]).cast<float>());
            for (int j = cp + 1; true; ++j) {
                if (j == int(poly.points.size()))
                    j = 0;
                writer.extrude(unscale(poly.points[j]).cast<float>());
                if (j == cp)
                    break;
            }
        }

        writer.append("; WIPE_TOWER_BRIM_END\n");

        // Save actual brim width only on first layer
        if (first_layer) {
            m_wipe_tower_brim_width_real = loops_num * spacing;
        }
    }

    // NEOTKO_NEOTOWER_TAG s115 WALL==BRIM — restore normal flow + height tag now
    // that BOTH the canonical wall AND its brim have been emitted at the box-in-
    // drawer boost. Moved here so the brim shares the wall's bridge.
    if (_bd_wall_mult > 1.f) {
        writer.set_extrusion_flow(m_extrusion_flow);
        writer.append(std::string(";") + GCodeProcessor::reserved_tag(GCodeProcessor::ETags::Height)
                      + float_to_string_decimal_point(m_layer_height) + "\n");
    }

    // Now prepare future wipe.
    int i = poly.closest_point_index(Point::new_scale(writer.x(), writer.y()));
    writer.add_wipe_point(writer.pos());
    writer.add_wipe_point(unscale(poly.points[i == 0 ? int(poly.points.size()) - 1 : i - 1]).cast<float>());

    writer.append(";" + GCodeProcessor::reserved_tag(GCodeProcessor::ETags::Wipe_Tower_End) + "\n");

    // Ask our writer about how much material was consumed.
    // Skip this in case the layer is sparse and config option to not print sparse layers is enabled.
    if (!m_no_sparse_layers || toolchanges_on_layer || first_layer) {
        if (m_current_tool < m_used_filament_length.size())
            m_used_filament_length[m_current_tool] += writer.get_and_reset_used_filament_length();
        m_current_height += m_layer_info->height;
    }

    return construct_tcr(writer, false, old_tool, true);
}

// Static method to get the radius and x-scaling of the stabilizing cone base.
std::pair<double, double> NeoWipeTower::get_wipe_tower_cone_base(double width, double height, double depth, double angle_deg)
{
    double R             = std::tan(Geometry::deg2rad(angle_deg / 2.)) * height;
    double fake_width    = 0.66 * width;
    double diag          = std::hypot(fake_width / 2., depth / 2.);
    double support_scale = 1.;
    if (R > diag) {
        double w      = fake_width;
        double sin    = 0.5 * depth / diag;
        double tan    = depth / w;
        double t      = (R - diag) * sin;
        support_scale = (w / 2. + t / tan + t * tan) / (w / 2.);
    }
    return std::make_pair(R, support_scale);
}

// Static method to extract wipe_volumes[from][to] from the configuration.
std::vector<std::vector<float>> NeoWipeTower::extract_wipe_volumes(const PrintConfig& config)
{
    // Get wiping matrix to get number of extruders and convert vector<double> to vector<float>:
    std::vector<float> wiping_matrix(cast<float>(config.flush_volumes_matrix.values));
    auto               scale = config.flush_multiplier;

    // The values shall only be used when SEMM is enabled. The purging for other printers
    // is determined by filament_minimal_purge_on_wipe_tower.
    if (!config.purge_in_prime_tower.value || !config.single_extruder_multi_material.value)
        std::fill(wiping_matrix.begin(), wiping_matrix.end(), 0.f);

    // Extract purging volumes for each extruder pair:
    std::vector<std::vector<float>> wipe_volumes;
    const unsigned int              number_of_extruders = (unsigned int) (sqrt(wiping_matrix.size()) + EPSILON);
    for (size_t i = 0; i < number_of_extruders; ++i)
        wipe_volumes.push_back(
            std::vector<float>(wiping_matrix.begin() + i * number_of_extruders, wiping_matrix.begin() + (i + 1) * number_of_extruders));

    // Also include filament_minimal_purge_on_wipe_tower. This is needed for the preview.
    for (unsigned int i = 0; i < number_of_extruders; ++i)
        for (unsigned int j = 0; j < number_of_extruders; ++j)
            wipe_volumes[i][j] = std::max<float>(wipe_volumes[i][j] * scale, get_value_at(config, config.filament_minimal_purge_on_wipe_tower, ConfigFlowDomain::Filament, j));

    return wipe_volumes;
}

static float get_wipe_depth(float volume, float layer_height, float perimeter_width, float extra_flow, float extra_spacing, float width, int line_cushion = 1)
{
    float length_to_extrude = (volume_to_length(volume, perimeter_width, layer_height)) / extra_flow;
    length_to_extrude       = std::max(length_to_extrude, 0.f);

    // NEOTKO_NEOTOWER_TAG s136 — line_cushion default 1 keeps the stock reservation
    // byte-identical; NeoTower passes 2 to absorb the raster's box-full half-line margin.
    return (int(length_to_extrude / width) + line_cushion) * perimeter_width * extra_spacing;
}

// Appends a toolchange into m_plan and calculates neccessary depth of the corresponding box
void NeoWipeTower::plan_toolchange(float z_par, float layer_height_par, unsigned int old_tool, unsigned int new_tool, float wipe_volume, bool skip_ramming, bool synthetic, bool same_plane)
{
    assert(m_plan.empty() || m_plan.back().z <= z_par + WT_EPSILON); // refuses to add a layer below the last one

    // NEOTKO_FIX s49 / NEOTKO_NEOTOWER_TAG hardening P2 — use a tighter epsilon for
    // new-layer creation. WT_EPSILON (1e-3) was too large: the last sublayer of a
    // MultiPass group sits ~0.0002mm below the nominal real-layer z, so WT_EPSILON
    // would merge the sublayer z-group and the real-layer z-group into ONE plan
    // entry, mixing incompatible tool-change chains. Z_EPS_PLAN (1e-4) keeps them
    // separate; real consecutive layers are ≥0.05mm apart so none legitimately merge.
    constexpr float WT_LAYER_Z_EPS = NeoTowerZ::Z_EPS_PLAN;
    if (m_plan.empty() || m_plan.back().z + WT_LAYER_Z_EPS < z_par) { // if we moved to a new layer, we'll add it to m_plan first
        m_plan.push_back(WipeTowerInfo(z_par, layer_height_par));
        // NEOTKO_NEOTOWER_TAG s102/s102-h — caller-declared synthetic flags
        // (NeoTower knows; we no longer infer from float gaps).
        m_plan.back().is_synthetic  = synthetic;
        m_plan.back().is_same_plane = synthetic && same_plane;
        // NEOTKO_NEOTOWER_TAG s351 — §35.14: el PRIMER plano de la torre va sobre la cama y
        // no tiene canónica debajo, así que no puede ser una sintética (cajón con inset, sin
        // brim, fuera de la propagación «abajo ≥ arriba»). Pasa cuando hay subcapas por debajo
        // del primer plano real (bottom / sticker bottom en la cama): sin esto la capa 0 de la
        // torre eran franjas sueltas sobre la cama, sin base y sin brim. Promovido a real hereda
        // lo de stock en primera capa: profundidad de toda la torre, relleno sólido y brim.
        // Inerte cuando el primer plano ya es real (cualquier impresión sin subcapas en la cama).
        if (synthetic && m_plan.size() == 1) {
            m_plan.back().is_synthetic  = false;
            m_plan.back().is_same_plane = false;
            if (NeoDebug::enabled(NeoDebug::WIPETOWER)) {
                std::ofstream _bb(NeoDebug::log_path(NeoDebug::WIPETOWER), std::ios::app);
                _bb << "[NEOTOWER] BED_BASE s351 z=" << z_par << " h=" << layer_height_par
                    << " old=T" << old_tool << " new=T" << new_tool
                    << " → primer plano de la torre promovido a real (base + brim de primera capa)\n";
            }
        }
    } else if (!m_plan.empty()) {
        if (!synthetic) {
            // A real-plane event landing on an existing entry promotes it to real.
            m_plan.back().is_synthetic  = false;
            m_plan.back().is_same_plane = false;
        } else if (!same_plane) {
            // A staircase event landing on a lámina-flagged entry demotes it.
            m_plan.back().is_same_plane = false;
        }
    }

    if (m_first_layer_idx == size_t(-1) && (!m_no_sparse_layers || old_tool != new_tool || m_plan.size() == 1))
        m_first_layer_idx = m_plan.size() - 1;

    if (old_tool == new_tool) // new layer without toolchanges - we are done
        return;

    // this is an actual toolchange - let's calculate depth to reserve on the wipe tower
    float ramming_lw = neotko_ram_base_width(size_t(old_tool)) * m_filpar[old_tool].ramming_line_width_multiplicator;
    // NEOTKO_NEOTOWER_TAG s103-bd — synthetic toolchanges wipe inside the original
    // box (1 bead X-inset per side in the grown drawer) → their usable width is
    // 2·pw narrower. With drawer growth = +2·pw this recovers the pre-s103-bd width.
    // Additive: synthetic=false (stock) leaves the Snapmaker multitool formula intact.
    float width      = m_wipe_tower_width - m_perimeter_width - 2 * ramming_lw
                       - (synthetic ? 2.f * m_perimeter_width : 0.f);
    // Orca: For non-SEMM multi-toolhead, ramming_speed contains only flow (not speed), so 0.25f * flow is meaningless.
    // Use the actual multitool_ramming_volume instead.
    float ramming_volume = m_semm
        ? 0.25f * std::accumulate(m_filpar[old_tool].ramming_speed.begin(), m_filpar[old_tool].ramming_speed.end(), 0.f)
        : m_filpar[old_tool].multitool_ramming_volume;
    // NEOTKO_NEOTOWER_TAG s67/s78 — wipe-tower depth flooring. Synthetic MultiPass /
    // Local-Z sublayers can carry microscopic heights (0.04 vs 0.2) → the depth
    // divisor shrinks → wiping/ramming depth inflates and the tower becomes huge.
    // Floor the height used for DEPTH MATH ONLY to the real min layer height (0.04).
    // The G-code E values still use the true micro-sublayer height, so flow is 100%
    // unchanged. No-op for heights ≥ 0.04 (every stock layer) → inert on the stock path.
    float height_for_depth  = std::max(layer_height_par, 0.04f);
    // NEOTKO_NEOTOWER_TAG s104 — F1 purge compaction. For synthetic (sandwich)
    // toolchanges only: boost the wipe flow up to the configured cap, never past an
    // equivalent height of nozzle/2 (~the nominal layer height, same anchor s67 used).
    // The wipe then needs 1/mult of the band depth; the deposited VOLUME is unchanged
    // (length/mult x flow*mult). mult is stored on the ToolChange so toolchange_Wipe
    // emits with the exact value this reservation was computed with (reserve == emission).
    // Inert on stock: synthetic=false → _neo_mult stays 1.
    float _neo_mult = 1.f;
    if (synthetic && m_neo_purge_compaction > 1.f + WT_EPSILON) {
        const float _h_cap = 0.5f * m_filpar[old_tool].nozzle_diameter;
        const float _h_eff = std::min(_h_cap, height_for_depth * m_neo_purge_compaction);
        _neo_mult = std::max(1.f, _h_eff / height_for_depth);
    }
    float length_to_extrude = volume_to_length(ramming_volume, ramming_lw, height_for_depth);
    // NEOTKO_NEOTOWER_TAG s127 — skip_ramming TCs (sandwich sublayers/bridges, s79b)
    // skip the ramming DEPOSIT in toolchange_Unload; they must also reserve NO ramming
    // DEPTH here. The 2.3.4 multitool formula (multitool_ramming_volume, default 10mm³)
    // reserves it unconditionally → the per-sublayer reservation SUMS and plan_tower
    // propagates a giant depth downward → tower inflates ~3× (27.4 vs 9.4mm, sandwich
    // top). The fork's old 0.25*accumulate(ramming_speed) gave ~0 for multitool (empty
    // ramming_speed), so this never surfaced. Gating by skip_ramming restores the fork's
    // effective behavior. Inert on the stock path (stock TCs pass skip_ramming=false).
    // NEOTKO_NEOTOWER_TAG s310 — neotower_no_ramming reserves no ramming depth either:
    // the whole box goes to the wipe, exactly like a per-TC skip_ramming sublayer.
    bool  has_ramming       = !skip_ramming && !m_neo_no_ramming &&
                              (m_enable_filament_ramming || m_filpar[old_tool].multitool_ramming);
    float num_lines         = has_ramming ? std::max(1.0f, std::ceil(length_to_extrude / width)) : 0.f;
    float ramming_depth     = num_lines * ramming_lw * m_filpar[old_tool].ramming_step_multiplicator *
                              m_extra_spacing_ramming;
    float first_wipe_line   = -(width * ((length_to_extrude / width) - int(length_to_extrude / width)) - width);

    float first_wipe_volume = length_to_volume(first_wipe_line, m_perimeter_width * m_extra_flow * _neo_mult, height_for_depth);
    // NEOTKO_NEOTOWER_TAG s136 — wipe-box coherence (Plan == Emisión == raster).
    // The stock reserve models (wipe_volume − first_wipe) with a single line cushion, but
    // toolchange_Wipe sweeps the FULL wipe_volume and its box-full break (writer.y() >
    // lu.y − 0.5·line_width) eats ~half a line. At low line-counts — sandwich/ColorStitch
    // sublayers carry low volume (5 mm³) at the high delta-Z height eff_layer_height gives
    // the FIRST sublayer of a drawer group — that cushion is consumed and the box truncates
    // the purge before the ordered volume (carolina #18: 4 lines instead of ~6 → ~35% of the
    // colour flush lost → cold-start + feed noise when it returns to the part). For NeoTower-
    // driven towers (gap_wall OFF, set in NeoTower::generate) reserve for the FULL volume and
    // add one extra cushion line so reserve ≥ raster. Inert on the stock Classic tower
    // (gap_wall default ON → original first_wipe subtraction + cushion 1, byte-identical).
    const bool  _neo_driven    = !m_use_gap_wall;
    const float _vol_for_depth = _neo_driven ? wipe_volume : (wipe_volume - first_wipe_volume);
    const int   _line_cushion  = _neo_driven ? 2 : 1;
    float wiping_depth      = get_wipe_depth(_vol_for_depth, height_for_depth, m_perimeter_width, m_extra_flow * _neo_mult,
                                             m_extra_spacing_wipe, width, _line_cushion);

    m_plan.back().tool_changes.push_back(
        WipeTowerInfo::ToolChange(old_tool, new_tool, ramming_depth + wiping_depth, ramming_depth, first_wipe_line, wipe_volume,
                                  skip_ramming || m_neo_no_ramming)); // NEOTKO_NEOTOWER_TAG s310
    m_plan.back().tool_changes.back().flow_mult = _neo_mult; // NEOTKO_NEOTOWER_TAG s104
}

void NeoWipeTower::plan_local_z_toolchange(float z_par, float layer_height_par, unsigned int old_tool, unsigned int new_tool, float wipe_volume)
{
    assert(m_plan.empty() || m_plan.back().z <= z_par + WT_EPSILON);

    // NEOTKO_LOCALZ_TAG s355 — the SAME new-layer epsilon as plan_toolchange() (Z_EPS_PLAN), not
    // WT_EPSILON (1e-3): a sandwich sublayer entry sits 2e-4 below its real layer, and with the
    // coarse epsilon the Local-Z toolchanges would hang on that entry — one plan layer too early,
    // out of step with GCode's positional consumption. (Same lesson as NEOTOWER.md §24.2: one
    // decision, one constant.)
    if (m_plan.empty() || m_plan.back().z + NeoTowerZ::Z_EPS_PLAN < z_par)
        m_plan.push_back(WipeTowerInfo(z_par, layer_height_par));

    if (m_first_layer_idx == size_t(-1) && (!m_no_sparse_layers || old_tool != new_tool || m_plan.size() == 1))
        m_first_layer_idx = m_plan.size() - 1;

    if (old_tool == new_tool)
        return;

    float ramming_lw         = neotko_ram_base_width(size_t(old_tool)) * m_filpar[old_tool].ramming_line_width_multiplicator;
    float width             = m_wipe_tower_width - m_perimeter_width - 2 * ramming_lw;
    float ramming_volume    = m_semm
        ? 0.25f * std::accumulate(m_filpar[old_tool].ramming_speed.begin(), m_filpar[old_tool].ramming_speed.end(), 0.f)
        : m_filpar[old_tool].multitool_ramming_volume;
    float length_to_extrude = volume_to_length(ramming_volume, ramming_lw, layer_height_par);
    // NEOTKO_NEOTOWER_TAG s310 — neotower_no_ramming (see plan_toolchange).
    bool  has_ramming       = !m_neo_no_ramming && (m_enable_filament_ramming || m_filpar[old_tool].multitool_ramming);
    float num_lines         = has_ramming ? std::max(1.0f, std::ceil(length_to_extrude / width)) : 0.f;
    float ramming_depth     = num_lines * ramming_lw * m_filpar[old_tool].ramming_step_multiplicator *
                              m_extra_spacing_ramming;
    float first_wipe_line   = -(width * ((length_to_extrude / width) - int(length_to_extrude / width)) - width);

    float first_wipe_volume = length_to_volume(first_wipe_line, m_perimeter_width * m_extra_flow, layer_height_par);
    float wiping_depth      = get_wipe_depth(wipe_volume - first_wipe_volume, layer_height_par, m_perimeter_width, m_extra_flow,
                                             m_extra_spacing_wipe, width);

    m_plan.back().local_z_tool_changes.push_back(
        WipeTowerInfo::ToolChange(old_tool, new_tool, ramming_depth + wiping_depth, ramming_depth, first_wipe_line, wipe_volume));
}

void NeoWipeTower::plan_local_z_reserve(float z_par, float layer_height_par, size_t reserve_slot_count, float wipe_volume)
{
    if (reserve_slot_count == 0)
        return;

    assert(m_plan.empty() || m_plan.back().z <= z_par + WT_EPSILON);

    if (m_plan.empty() || m_plan.back().z + WT_EPSILON < z_par)
        m_plan.push_back(WipeTowerInfo(z_par, layer_height_par));

    const float mini_wipe_depth = m_local_z_wipe_tower_purge_lines * m_perimeter_width * m_extra_spacing_wipe;
    const float wipe_width      = std::max(0.f, m_wipe_tower_width - 3.f * m_perimeter_width);
    const float wiping_depth    = wipe_width > WT_EPSILON ?
                                      get_wipe_depth(std::max(0.f, wipe_volume), layer_height_par, m_perimeter_width, m_extra_flow,
                                                     m_extra_spacing_wipe, wipe_width) :
                                      0.f;

    float max_ramming_depth = 0.f;
    if (wipe_width > WT_EPSILON) {
        for (const FilamentParameters& filament : m_filpar) {
            // NEOTKO_NEOTOWER_TAG s310 — neotower_no_ramming: no ramming depth to budget.
            const bool do_ramming = !m_neo_no_ramming &&
                                    ((m_semm && m_enable_filament_ramming) || filament.multitool_ramming);
            if (!do_ramming || filament.ramming_speed.empty())
                continue;

            const float ram_base   = neotko_ram_base_width(size_t(&filament - m_filpar.data()));   // NEOTKO_VNOZZLE_TAG
            const float line_width = ram_base * filament.ramming_line_width_multiplicator;
            const float line_step =
                (ram_base * filament.ramming_line_width_multiplicator * filament.ramming_step_multiplicator) *
                m_extra_spacing_ramming;
            if (line_width <= WT_EPSILON || line_step <= WT_EPSILON)
                continue;

            const float ramming_volume = m_semm
                ? 0.25f * std::accumulate(filament.ramming_speed.begin(), filament.ramming_speed.end(), 0.f)
                : filament.multitool_ramming_volume;
            const float length_to_extrude = volume_to_length(ramming_volume, line_width, layer_height_par);
            const float ramming_depth =
                (std::max(1.0f, std::ceil(length_to_extrude / wipe_width)) * line_step);
            max_ramming_depth = std::max(max_ramming_depth, ramming_depth);
        }
    }

    const float full_toolchange_depth = max_ramming_depth + wiping_depth;
    const float slot_depth =
        std::max(2.5f * m_perimeter_width, std::max(mini_wipe_depth + m_perimeter_width, full_toolchange_depth + m_perimeter_width));

    WipeTowerInfo &layer = m_plan.back();
    layer.local_z_reserve_slot_depth = std::max(layer.local_z_reserve_slot_depth, slot_depth);
    layer.local_z_reserve_slot_count += reserve_slot_count;
}

void NeoWipeTower::plan_tower()
{
    // Calculate m_wipe_tower_depth (maximum depth for all the layers) and propagate depths downwards
    m_wipe_tower_depth = 0.f;
    for (auto& layer : m_plan)
        layer.depth = 0.f;
    m_wipe_tower_height = m_plan.empty() ? 0.f : m_plan.back().z;
    m_current_height    = 0.f;

    // NEOTKO_NEOTOWER_TAG s103-bd — window rule (box-in-drawer, Y axis). Each real
    // (canonical) entry must enclose its window's synthetic content by one bead per
    // side in Y: depth_real ≥ max(depth_synth in the preceding synthetic run) + 2·pw.
    // Runs BEFORE the propagation loop so the enlarged canonical depth propagates down.
    // No-op without synthetic entries (stock + non-sandwich NeoTower unchanged).
    //
    // NEOTKO_NEOTOWER_TAG s239 — Z-OVERLAP FIX. La regla de arriba es de CONTENCIÓN
    // (`max`), y para una LÁMINA hace falta una regla ADITIVA (`suma`). Distinción:
    //
    //   · staircase (`is_synthetic && !is_same_plane`) → plano propio, en el hueco
    //     entre dos capas reales. Puede compartir la MISMA franja de Y con la canónica
    //     porque están a Z distintas: contener basta. Regla `max`, intacta.
    //   · lámina (`is_synthetic && is_same_plane`) → MISMO plano físico que la
    //     canónica. Comparte la banda de Z, así que sólo puede repartirse en Y, y para
    //     eso la caja tiene que dar para la banda de la canónica MÁS la de la lámina.
    //     Contener no basta: hay que SUMAR.
    //
    // Con `max` la canónica salía dimensionada para *envolver* la lámina y nada más
    // (medido en Fairphone-Case: lámina 6.6 → canónica 7.6, cuando su propia banda de
    // purga ya medía 7.2 y la ventana entera 7.1). `neo_plan_group_y_offsets` pedía
    // sitio después de la banda, no había, y su `wrap` mudo replantaba la lámina en
    // `win_lo` — encima de la canónica. Resultado: 0.1998 mm de material sobre
    // material en z=2/2.2/2.4 (V21 Z-OVERFILL ×3).
    //
    // Mismo patrón que el bug de V17 en s238 y misma lección: **validar/reservar por
    // elemento no cubre el conjunto**. Si varios elementos comparten un recurso —aquí
    // la profundidad de la caja en un plano— hay que medir la SUMA contra el recurso.
    //
    // La cuenta es la de `neo_plan_group_y_offsets`, para que reserva ≡ emisión:
    //     ventana útil = depth + pw − 2·pw = depth − pw
    //     ocupación    = banda de la canónica + Σ(lámina.depth + pw)
    //   ⇒ depth ≥ banda + Σ(lámina.depth + pw) + pw
    // Sólo crece en planos que llevan lámina (= pass pintado). Inerte en stock, en
    // NeoTower sin sandwich y en cualquier grupo puramente staircase.
    {
        float synth_max_depth = -1.f;   // staircase: contención (regla s103-bd)
        float lamina_box_sum  =  0.f;   // lámina: reparto en Y sobre el mismo plano
        for (auto& layer : m_plan) {
            if (layer.is_synthetic) {
                if (layer.is_same_plane)
                    lamina_box_sum += layer.planned_depth() + m_perimeter_width;
                else
                    synth_max_depth = std::max(synth_max_depth, layer.planned_depth());
            } else {
                if (synth_max_depth > 0.f)
                    layer.depth = std::max(layer.depth, synth_max_depth + 2.f * m_perimeter_width);
                if (lamina_box_sum > 0.f)
                    layer.depth = std::max(layer.depth,
                                           layer.planned_depth() + lamina_box_sum + m_perimeter_width);
                synth_max_depth = -1.f;
                lamina_box_sum  =  0.f;
            }
        }
    }

    for (int layer_index = int(m_plan.size()) - 1; layer_index >= 0; --layer_index) {
        float this_layer_depth    = std::max(m_plan[layer_index].depth, m_plan[layer_index].planned_depth());
        m_plan[layer_index].depth = this_layer_depth;

        // NEOTKO_NEOTOWER_TAG s103-bd — synthetic entries are not part of the
        // structural support chain (their boxes live 1 bead INSIDE the drawer; the
        // skin is canonical-to-canonical). They keep their own planned depth and
        // neither receive nor source the lower-≥-upper propagation. Inert on stock.
        if (m_plan[layer_index].is_synthetic)
            continue;

        if (this_layer_depth > m_wipe_tower_depth - m_perimeter_width)
            m_wipe_tower_depth = this_layer_depth + m_perimeter_width;

        for (int i = layer_index - 1; i >= 0; i--) {
            if (m_plan[i].is_synthetic) // s103-bd — keep the inset
                continue;
            if (m_plan[i].depth - this_layer_depth < 2 * m_perimeter_width)
                m_plan[i].depth = this_layer_depth;
        }
    }

    // NEOTKO_NEOTOWER_TAG s103/s104 — wall-on-wall taper constraint (zigurat).
    // Bounds the per-layer depth SHRINK to 2·pw (one perimeter per side) so every
    // canonical wall ring rests on the ring below. Reference is the previous EMITTING
    // (canonical) plane; synthetic shells are skipped (box-in-drawer, out of the skin
    // chain). m_wipe_tower_depth (global max) is unaffected.
    // ⚠️ Opt-in guard: the fork runs this unconditionally (NeoTower is the only tower
    // there), but neotower_zigurat defaults ON, so on the SHARED stock path it would
    // change depths. Gated on synthetic presence (proxy for "NeoTower active") to keep
    // the Snapmaker stock tower bit-identical. Replace with the real neotko_wipe_tower
    // gate when NeoTower is cabled (#4).
    bool _neo_has_synth = false;
    for (const auto& layer : m_plan)
        if (layer.is_synthetic) { _neo_has_synth = true; break; }
    if (m_neo_zigurat && _neo_has_synth) {
        size_t prev_emitting = 0;
        for (size_t i = 1; i < m_plan.size(); ++i) {
            if (m_plan[i].is_synthetic) // s103-bd — inset shells, out of the skin chain
                continue;
            m_plan[i].depth = std::max(m_plan[i].depth, m_plan[prev_emitting].depth - 2 * m_perimeter_width);
            prev_emitting = i;
        }
    }
}

void NeoWipeTower::save_on_last_wipe()
{
    for (m_layer_info = m_plan.begin(); m_layer_info < m_plan.end(); ++m_layer_info) {
        set_layer(m_layer_info->z, m_layer_info->height, 0, m_layer_info->z == m_plan.front().z, m_layer_info->z == m_plan.back().z);
        if (m_layer_info->tool_changes.size() == 0) // we have no way to save anything on an empty layer
            continue;

        // Which toolchange will finish_layer extrusions be subtracted from?
        int idx = first_toolchange_to_nonsoluble(m_layer_info->tool_changes);

        if (idx == -1) {
            // In this case, finish_layer will be called at the very beginning.
            finish_layer().total_extrusion_length_in_plane();
        }

        for (int i = 0; i < int(m_layer_info->tool_changes.size()); ++i) {
            auto& toolchange = m_layer_info->tool_changes[i];
            emit_planned_tool_change(&toolchange);

            if (i == idx) {
                float width = m_wipe_tower_width - 3 * m_perimeter_width; // width we draw into

                float volume_to_save           = length_to_volume(finish_layer().total_extrusion_length_in_plane(), m_perimeter_width,
                                                                  m_layer_info->height);
                float volume_left_to_wipe      = std::max(m_filpar[toolchange.new_tool].filament_minimal_purge_on_wipe_tower,
                                                          toolchange.wipe_volume_total - volume_to_save);
                float volume_we_need_depth_for = std::max(0.f, volume_left_to_wipe - length_to_volume(toolchange.first_wipe_line,
                                                                                                      m_perimeter_width * m_extra_flow,
                                                                                                      m_layer_info->height));
                float depth_to_wipe = get_wipe_depth(volume_we_need_depth_for, m_layer_info->height, m_perimeter_width, m_extra_flow,
                                                     m_extra_spacing_wipe, width);

                toolchange.required_depth = toolchange.ramming_depth + depth_to_wipe;
                toolchange.wipe_volume    = volume_left_to_wipe;
            }
        }
    }
}

// Return index of first toolchange that switches to non-soluble extruder
// ot -1 if there is no such toolchange.
int NeoWipeTower::first_toolchange_to_nonsoluble(const std::vector<WipeTowerInfo::ToolChange>& tool_changes) const
{
    // 使用 wipe_tower_filament 配置来决定哪个挤出机用于 wipe tower
    for (size_t idx = 0; idx < tool_changes.size(); ++idx) {
        if (!m_filpar[tool_changes[idx].new_tool].is_soluble)
            return idx;
    }
    return -1;
}

bool NeoWipeTower::layer_has_soluble_toolchange(const WipeTowerInfo &layer) const
{
    auto has_soluble = [this](const std::vector<WipeTowerInfo::ToolChange> &tool_changes) {
        return std::any_of(tool_changes.begin(), tool_changes.end(), [this](const WipeTowerInfo::ToolChange &toolchange) {
            return m_filpar[toolchange.new_tool].is_soluble || m_filpar[toolchange.old_tool].is_soluble;
        });
    };

    return has_soluble(layer.local_z_tool_changes) || has_soluble(layer.tool_changes);
}

float NeoWipeTower::cumulative_toolchange_depth_before(const WipeTowerInfo::ToolChange *tool_change) const
{
    if (tool_change == nullptr || m_layer_info == m_plan.end())
        return 0.f;

    float depth = 0.f;
    for (const WipeTowerInfo::ToolChange &entry : m_layer_info->local_z_tool_changes) {
        if (&entry == tool_change)
            return depth;
        depth += entry.required_depth;
    }
    for (const WipeTowerInfo::ToolChange &entry : m_layer_info->tool_changes) {
        if (&entry == tool_change)
            return depth;
        depth += entry.required_depth;
    }

    return depth;
}

static WipeTower::ToolChangeResult merge_tcr(WipeTower::ToolChangeResult& first, WipeTower::ToolChangeResult& second)
{
    assert(first.new_tool == second.initial_tool);
    WipeTower::ToolChangeResult out = first;
    if (first.end_pos != second.start_pos)
        out.gcode += "G1 X" + Slic3r::float_to_string_decimal_point(second.start_pos.x(), 3) + " Y" +
                     Slic3r::float_to_string_decimal_point(second.start_pos.y(), 3) + " F7200\n";
    out.gcode += second.gcode;
    out.extrusions.insert(out.extrusions.end(), second.extrusions.begin(), second.extrusions.end());
    out.end_pos      = second.end_pos;
    out.wipe_path    = second.wipe_path;
    out.initial_tool = first.initial_tool;
    out.new_tool     = second.new_tool;
    return out;
}

// For each layer, compute gap positions on the outer wall where B filament will enter.
// Gap X: on the wall closest to where ramming ends. Gap Y: ramming end + turnaround step + half line widths.
void NeoWipeTower::get_all_wall_skip_points()
{
    m_wall_skip_points.clear();
    m_wall_skip_points.resize(m_plan.size());

    for (size_t layer_id = 0; layer_id < m_plan.size(); ++layer_id) {
        const auto& layer = m_plan[layer_id];
        if (layer.tool_changes.empty()) continue;

        std::vector<Vec2f> skip_points;
        float              process_depth = 0.f;

        for (size_t tc_idx = 0; tc_idx < layer.tool_changes.size(); ++tc_idx) {
            const auto& tc = layer.tool_changes[tc_idx];
            // Gap on wall closest to where ramming ends; Y at ramming-wiping boundary
            bool do_ramming = !m_neo_no_ramming && // NEOTKO_NEOTOWER_TAG s310
                              ((m_semm && m_enable_filament_ramming) || m_filpar[tc.old_tool].multitool_ramming);
            float x = (predict_ramming_end_x((int) tc.old_tool, layer.height) < m_wipe_tower_width / 2.f) ? 0.f : m_wipe_tower_width;
            float y = process_depth + (do_ramming ? tc.ramming_depth : 0.f) + m_perimeter_width / 2.f;
            skip_points.emplace_back(x, y);
            process_depth += tc.required_depth;
        }
        m_wall_skip_points[layer_id] = std::move(skip_points);
    }
}

// Return pre-computed gap points for a given layer, with bounds check.
std::vector<Vec2f> NeoWipeTower::get_wall_skip_points(size_t layer_id)
{
    if (layer_id < m_wall_skip_points.size())
        return m_wall_skip_points[layer_id];
    return {};
}
// Processes vector m_plan and calls respective functions to generate G-code for the wipe tower.
// Normal per-layer toolchanges are appended into "result", while Local-Z phase-b toolchanges are
// emitted into "local_z_result" so G-code can consume them before the nominal layer loop.
// NEOTKO_NEOTOWER_TAG s104-F2 — Tetris Y allocator (plan-time). Synthetic sub-layer
// entries would otherwise all center on the tower depth and stack on top of each
// other in Y. Pack each synthetic group inside its canonical entry's window, after
// the canonical's own purge band. No-op without synthetic entries (every stock and
// non-sandwich-NeoTower group has i == start so the inner block never runs).
void NeoWipeTower::neo_plan_group_y_offsets()
{
    const float D  = m_wipe_tower_depth;
    const float pw = m_perimeter_width;
    // NEOTKO_NEODEBUG_CONSOLE_TAG s285 — was a static getenv latch of its own, which
        // meant the console could neither pause nor switch this site. Two atomics.
        const bool _t_dbg = NeoDebug::enabled(NeoDebug::WIPETOWER);

    // NEOTKO_NEOTOWER_TAG s239b — escritura INCONDICIONAL al canal para los invariantes de
    // este fichero. V22 salía sólo por BOOST_LOG_TRIVIAL, que no llega a
    // /tmp/neotko_wipetower.log: en el análisis de BT/BT-A "V22=0" no significaba "no hay
    // solape" sino "nadie lo podía leer". Un invariante que no se puede grepear no existe.
    auto _v22 = [](const std::string& msg) {
        std::ofstream _f(NeoDebug::log_path(NeoDebug::WIPETOWER), std::ios::app);
        _f << "[NEOTOWER] " << msg << "\n"; _f.flush();
        BOOST_LOG_TRIVIAL(error) << "[NeoTower]" << msg;
    };

    // Censo del asignador: cuántos grupos vio y qué hizo con cada lámina. Sin esto,
    // `TETRIS-F2` a cero es ambiguo — no distingue "no había grupos que colocar" de "los
    // había y ninguno cupo", que piden arreglos opuestos.
    size_t _n_groups = 0, _n_lam_ok = 0, _n_lam_nofit = 0, _n_lam_wrap = 0, _n_lam_overlap = 0;

    size_t start = 0;
    for (size_t i = 0; i < m_plan.size(); ++i) {
        if (m_plan[i].is_synthetic)
            continue;                       // group continues until its canonical
        if (i > start) {                    // group with at least one synthetic
            ++_n_groups;
            const WipeTowerInfo& canon = m_plan[i];
            // Physical window = the canonical's box, placed with the STOCK formula
            // generate() will use for it (centered when smaller than the tower, else
            // shift 0) and its parity. Window length is parity-independent.
            const float s_c     = (canon.depth < D - pw) ? (D - canon.depth - pw) / 2.f : 0.f;
            const float box_c   = canon.depth + pw;
            const bool  flip_c  = (i % 2 == 0);   // m_internal_rotation = 180·(i+1)
            // Window = canonical box MINUS 1·pw per side (the s103-bd window rule
            // delivered the wall-channel Y-inset via centering; with allocated
            // positions the inset is enforced by the window bounds instead).
            const float win_lo  = (flip_c ? std::max(0.f, D - s_c - box_c) : s_c) + pw;
            const float win_hi  = win_lo + box_c - 2.f * pw;
            // Canonical's own purge band (local [0..toolchanges_depth], shift s_c).
            const float tc_c    = canon.toolchanges_depth();
            const float band_lo = flip_c ? (D - s_c - tc_c) : s_c;
            const float band_hi = band_lo + tc_c;
            const float after_band = (band_hi > win_lo - 0.01f && band_hi < win_hi - 0.01f) ? band_hi : win_lo;
            float cursor = after_band;
            // Two passes: lámina entries FIRST (same plane as canonical → must claim
            // the after-band zone while free), then staircase entries (own plane).
            for (int pass = 0; pass < 2; ++pass)
            for (size_t k = start; k < i; ++k) {
                WipeTowerInfo& e = m_plan[k];
                if ((pass == 0) != e.is_same_plane)
                    continue;
                const float box_e = e.depth + pw;
                if (box_e > (win_hi - win_lo) + 0.01f) {
                    // NEOTKO_NEOTOWER_TAG s239 — no cabe ni sola en la ventana.
                    if (e.is_same_plane) {
                        ++_n_lam_nofit;
                        _v22("[VALIDATE] V22 LAMINA-NO-FIT z=" + std::to_string(e.z)
                             + " box=" + std::to_string(box_e)
                             + " > ventana=" + std::to_string(win_hi - win_lo)
                             + " -> se queda con el centrado stock y pisara la canonica (banda=["
                             + std::to_string(band_lo) + ".." + std::to_string(band_hi) + "])");
                    }
                    continue;               // cannot fit: keep stock centering
                }
                if (cursor + box_e > win_hi + 0.01f) {
                    // NEOTKO_NEOTOWER_TAG s239 — el `wrap` es "apilado aceptado", y para
                    // una staircase lo es (plano propio, otra Z). Para una LÁMINA no:
                    // comparte banda de Z con la canónica, así que volver a `win_lo`
                    // significa depositar sobre material ya depositado. Hasta s239 esto
                    // pasaba en silencio y el bug sólo se veía releyendo el gcode.
                    if (e.is_same_plane) {
                        ++_n_lam_wrap;
                        _v22("[VALIDATE] V22 LAMINA-WRAP z=" + std::to_string(e.z)
                             + " cursor=" + std::to_string(cursor)
                             + " box=" + std::to_string(box_e)
                             + " win=[" + std::to_string(win_lo) + ".." + std::to_string(win_hi)
                             + "] -> wrap a win_lo sobre la banda canonica (banda=["
                             + std::to_string(band_lo) + ".." + std::to_string(band_hi)
                             + "]) - reserva de profundidad insuficiente (plan_tower s239)");
                    }
                    cursor = win_lo;        // wrap (accepted stacking)
                }
                const float p      = cursor;
                const bool  flip_e = (k % 2 == 0);
                const float s      = flip_e ? (D - p - box_e) : p;
                if (s >= -0.01f && s + box_e <= D + 0.01f) {
                    e.neo_y_shift_planned = std::max(0.f, s);
                    cursor = p + box_e;
                    if (_t_dbg) {
                        std::ofstream _t_log(NeoDebug::log_path(NeoDebug::WIPETOWER), std::ios::app);
                        _t_log << "[TETRIS-F2] alloc entry=" << k << " z=" << e.z
                               << " box=" << box_e
                               << " phys=[" << p << ".." << (p + box_e) << "]"
                               << " shift=" << e.neo_y_shift_planned
                               << " flip=" << flip_e
                               << " win=[" << win_lo << ".." << win_hi << "]"
                               << " canon_band=[" << band_lo << ".." << band_hi << "]"
                               << (e.is_same_plane ? " [LAMINA]" : " [STAIRCASE]")
                               << "\n";
                        _t_log.flush();
                    }
                    // NEOTKO_NEOTOWER_TAG s239 — V22 LAMINA-OVERLAP: la invariante de
                    // verdad, medida sobre la posición FÍSICA final y no sobre el camino
                    // que llevó a ella (los dos avisos de arriba cubren las dos causas
                    // conocidas; éste cubre también las que no conocemos). Una lámina
                    // comparte banda de Z con su canónica, así que su franja de Y tiene
                    // que ser DISJUNTA. Las staircase están exentas por diseño: viven en
                    // otra Z y solaparse en Y es legítimo.
                    // NEOTKO_NEOTOWER_TAG s239c — OJO con el espacio de coordenadas: hay DOS.
                    // `p` (= cursor) es la posición FÍSICA, y es en la que están expresados
                    // win_lo/win_hi y band_lo/band_hi. `s` es el shift que se guarda en
                    // neo_y_shift_planned, ya convertido a la paridad de ESA entrada
                    // (s = flip_e ? D-p-box_e : p) porque m_internal_rotation alterna 180° por
                    // capa de plan. La primera versión de V22 comparaba `s` contra la banda
                    // física y denunciaba 8 solapes falsos en BT-A — todos entradas con
                    // flip_e=true colocadas correctamente en after_band o win_lo.
                    const float _lo = p, _hi = p + box_e;
                    const float _ov = std::min(_hi, band_hi) - std::max(_lo, band_lo);
                    if (e.is_same_plane) {
                        if (_ov > 0.01f) {
                            ++_n_lam_overlap;
                            _v22("[VALIDATE] V22 LAMINA-OVERLAP z=" + std::to_string(e.z)
                                 + " lamina_Y=[" + std::to_string(_lo) + ".." + std::to_string(_hi)
                                 + "] canonica_Y=[" + std::to_string(band_lo) + ".."
                                 + std::to_string(band_hi) + "] solape=" + std::to_string(_ov)
                                 + " mm en la MISMA banda de Z -> material sobre material");
                        } else {
                            ++_n_lam_ok;
                        }
                    }
                }
            }
        }
        start = i + 1;
    }

    // NEOTKO_NEOTOWER_TAG s239b — censo SIEMPRE, aunque no haya hecho nada. Con
    // `grupos=0` el asignador no tenía nada que colocar (las láminas se separan por el
    // flip de paridad + la caja más profunda de s239, que es un resultado válido); con
    // `grupos>0` y `ok=0` sí hay un problema de sitio. Sin esta línea las dos situaciones
    // se ven igual desde el log: en blanco.
    _v22("[VALIDATE] V22 censo asignador Y: plan=" + std::to_string(m_plan.size())
         + " grupos_con_sintetico=" + std::to_string(_n_groups)
         + " | laminas OK=" + std::to_string(_n_lam_ok)
         + " no_cabe=" + std::to_string(_n_lam_nofit)
         + " wrap=" + std::to_string(_n_lam_wrap)
         + " SOLAPE=" + std::to_string(_n_lam_overlap));
}

void NeoWipeTower::generate(std::vector<std::vector<WipeTower::ToolChangeResult>>& result,
                          std::vector<std::vector<WipeTower::ToolChangeResult>>& local_z_result)
{
    if (m_plan.empty())
        return;

    plan_tower();

    if (m_wall_type == int(WipeTowerWallType::wtwRib)) {
        float square_width = align_ceil(std::sqrt(std::fabs(m_wipe_tower_depth * m_wipe_tower_width)), m_perimeter_width);
        m_wipe_tower_width = square_width;

        int planSize = static_cast<int>(m_plan.size());
        for (int idx = 0; idx < planSize; idx++) {
            for (auto& toolchange : m_plan[idx].tool_changes) {
                toolchange = set_toolchange(toolchange.old_tool, toolchange.new_tool, m_plan[idx].height, toolchange.wipe_volume);
            }
            for (auto& toolchange : m_plan[idx].local_z_tool_changes) {
                toolchange = set_toolchange(toolchange.old_tool, toolchange.new_tool, m_plan[idx].height, toolchange.wipe_volume);
            }
        }
        plan_tower(); // need Re-calculate depth
    }

    float diagonal = sqrt(m_wipe_tower_depth * m_wipe_tower_depth + m_wipe_tower_width * m_wipe_tower_width);
    m_rib_length   = std::max({m_rib_length, diagonal});
    m_rib_length += m_extra_rib_length;
    m_rib_length = std::max(diagonal, m_rib_length);
    m_rib_width  = std::min(m_rib_width, std::min(m_wipe_tower_depth, m_wipe_tower_width) / 2.f); // Ensure that the rib wall of the wipetower are attached to the infill.

    if (m_use_gap_wall)
        get_all_wall_skip_points();

    neo_plan_group_y_offsets(); // NEOTKO_NEOTOWER_TAG s104-F2 (after depths are final)

    m_layer_info     = m_plan.begin();
    m_current_height = 0.f;

    // We don't know which extruder to start with, so take the first actual toolchange on the tower.
    for (const auto& layer : m_plan) {
        if (!layer.local_z_tool_changes.empty()) {
            m_current_tool = layer.local_z_tool_changes.front().old_tool;
            break;
        }
        if (!layer.tool_changes.empty()) {
            m_current_tool = layer.tool_changes.front().old_tool;
            break;
        }
    }

    m_used_filament_length.assign(m_used_filament_length.size(), 0.f); // reset used filament stats
    assert(m_used_filament_length_until_layer.empty());
    m_used_filament_length_until_layer.emplace_back(0.f, m_used_filament_length);

    m_old_temperature = -1; // reset last temperature written in the gcode

    for (const NeoWipeTower::WipeTowerInfo& layer : m_plan) {
        std::vector<WipeTower::ToolChangeResult> layer_result;
        std::vector<WipeTower::ToolChangeResult> local_z_layer_result;
        BOOST_LOG_TRIVIAL(debug) << "Wipe tower layer plan"
                                 << " z=" << layer.z
                                 << " height=" << layer.height
                                 << " nominal_toolchanges=" << layer.tool_changes.size()
                                 << " local_z_toolchanges=" << layer.local_z_tool_changes.size()
                                 << " reserve_slots=" << layer.local_z_reserve_slot_count
                                 << " planned_depth=" << layer.planned_depth();
        set_layer(layer.z, layer.height, 0, false /*layer.z == m_plan.front().z*/, layer.z == m_plan.back().z);
        // NEOTKO_NEOTOWER_TAG s102 — hard-sync m_layer_info to the entry being
        // generated (Teoría C). set_layer()'s while loop advances only while
        // m_layer_info->z < print_z - WT_EPSILON (1e-3); NeoTower sub-entries sit
        // 0.0002–0.001 mm apart, so the iterator stalls one entry behind and every
        // m_layer_info-derived value (depth, height, tool_overrides key, synthetic
        // guards) reads the wrong entry. Inside this loop we know the exact entry,
        // so assign the iterator directly. Inert on stock (epsilon walk lands here too).
        m_layer_info = m_plan.begin() + (&layer - m_plan.data());
        m_internal_rotation += 180.f;

        // NEOTKO_NEOTOWER_TAG s104-F2 — Tetris-allocated position for this synthetic
        // entry (see neo_plan_group_y_offsets); overrides centering. Inert on stock
        // (neo_y_shift_planned stays -1 for every non-synthetic entry → falls through
        // to the exact stock centering below).
        if (m_layer_info->neo_y_shift_planned >= 0.f)
            m_y_shift = m_layer_info->neo_y_shift_planned;
        else if (m_layer_info->depth < m_wipe_tower_depth - m_perimeter_width)
            m_y_shift = (m_wipe_tower_depth - m_layer_info->depth - m_perimeter_width) / 2.f;
        else
            // NEOTKO_NEOTOWER_TAG s103-bd — reset the shift for full-depth entries.
            // m_y_shift PERSISTS across plan entries; with synthetic (small-depth → large
            // centering shift) entries interleaving full-depth real ones, a real entry that
            // skipped the if kept the previous synthetic's shift, flipped each layer by the
            // 180° internal rotation = the zig-zag tower the user sees in side view. Stock
            // never hits this (uniform depth propagation → consecutive depths equal → the
            // if is consistently taken or not, and m_y_shift starts at 0) → Classic-safe.
            m_y_shift = 0.f;

        // NEOTKO_NEOTOWER_TAG — apply cross-group tool state override if registered.
        // NeoTower sets these before generate() when a sublayer identity event (T→T)
        // leaves m_current_tool at the wrong value for the next plan layer. Inert on
        // stock: m_tool_overrides is empty for every non-NeoTower slice.
        {
            const size_t _plan_li = static_cast<size_t>(m_layer_info - m_plan.begin());
            auto _ov = m_tool_overrides.find(_plan_li);
            if (_ov != m_tool_overrides.end())
                m_current_tool = _ov->second;
        }

        // NEOTKO_NEOTOWER_TAG s104 — TETRIS2.0 INSTRUMENTATION INJECTION POINT (not ported).
        // The fork emits a per-entry [TETRIS2.0] log here (read-only diagnosis of the Y
        // allocator: group idx/size, summed planned depth in group, canonical depth,
        // margin, y_shift). Skipped to keep this port lean. To re-activate when debugging
        // a wired NeoTower, copy from the fork:
        //   FULLSPECTRUM095/src/libslic3r/GCode/NeoWipeTower.cpp
        //     · group arrays  _t_group_idx / _t_group_size / _t_group_sum /
        //       _t_group_canon_depth  — built once BEFORE this emission loop (fork ~3260,
        //       "Tetris Fase 2.0 instrumentation (read-only)").
        //     · the per-entry log block itself (fork ~3341-3366).
        // ⚠️ This generate() diverged from the fork (Snapmaker Local-Z + rib re-plan +
        // gap_wall), so line numbers drift — match by the comment tags, not by line.
        // Gate is the usual ORCA_DEBUG_WIPETOWER / ORCA_DEBUG_ALL.

        int idx = first_toolchange_to_nonsoluble(layer.tool_changes);
        // NEOTKO_NEOTOWER_TAG s103-bd — post-sandwich layers: merge the finish (grid +
        // canonical wall ring) into the LAST nonsoluble toolchange, not the first. When
        // the entry below is synthetic, GCode's writer can enter this layer already on
        // the first planned TC's new_tool, so that first TCR is never dispatched and the
        // ring merged into it is lost. The layer's LAST TC defines its exit state and is
        // always requested. Inert on stock (requires a synthetic entry below).
        if (idx != -1 && m_layer_info != m_plan.begin() && (m_layer_info - 1)->is_synthetic) {
            for (int k = int(layer.tool_changes.size()) - 1; k > idx; --k)
                if (!m_filpar[layer.tool_changes[k].new_tool].is_soluble) {
                    idx = k;
                    break;
                }
        }
        WipeTower::ToolChangeResult finish_layer_tcr;

        for (const WipeTowerInfo::ToolChange &toolchange : layer.local_z_tool_changes)
            local_z_layer_result.emplace_back(emit_planned_tool_change(&toolchange));

        if (idx == -1) {
            // If there is no nominal-layer toolchange switching to non-soluble,
            // finish_layer still runs after any Local-Z toolchanges already planned
            // onto this tower layer.
            finish_layer_tcr = finish_layer();
        }

        for (int i = 0; i < int(layer.tool_changes.size()); ++i) {
            layer_result.emplace_back(emit_planned_tool_change(&layer.tool_changes[i]));
            if (i == idx) // finish_layer will be called after this toolchange
                finish_layer_tcr = finish_layer();
        }

        if (layer_result.empty()) {
            // there is nothing to merge finish_layer with
            layer_result.emplace_back(std::move(finish_layer_tcr));
        } else {
            if (idx == -1) {
                layer_result[0]              = merge_tcr(finish_layer_tcr, layer_result[0]);
                layer_result[0].force_travel = true;
            } else
                layer_result[idx] = merge_tcr(layer_result[idx], finish_layer_tcr);
        }

        result.emplace_back(std::move(layer_result));
        local_z_result.emplace_back(std::move(local_z_layer_result));

        if (m_used_filament_length_until_layer.empty() || m_used_filament_length_until_layer.back().first != layer.z)
            m_used_filament_length_until_layer.emplace_back();
        m_used_filament_length_until_layer.back() = std::make_pair(layer.z, m_used_filament_length);
    }
}

std::vector<std::pair<float, float>> NeoWipeTower::get_z_and_depth_pairs() const
{
    std::vector<std::pair<float, float>> out = {{0.f, m_wipe_tower_depth}};
    for (const WipeTowerInfo& wti : m_plan) {
        assert(wti.depth < wti.depth + WT_EPSILON);
        if (wti.depth < out.back().second - WT_EPSILON)
            out.emplace_back(wti.z, wti.depth);
    }
    if (out.back().first < m_wipe_tower_height - WT_EPSILON)
        out.emplace_back(m_wipe_tower_height, 0.f);
    return out;
}

static Vec2f rotate_local_z_reserve_point(const Vec2f& pt, float tower_width, float tower_depth, float y_shift, float internal_angle_deg)
{
    Vec2f shifted = pt;
    shifted.x() -= tower_width / 2.f;
    shifted.y() += y_shift - tower_depth / 2.f;
    const double angle = internal_angle_deg * double(M_PI / 180.);
    const double c     = std::cos(angle);
    const double s     = std::sin(angle);
    return Vec2f(float(shifted.x() * c - shifted.y() * s) + tower_width / 2.f,
                 float(shifted.x() * s + shifted.y() * c) + tower_depth / 2.f);
}

std::vector<std::vector<WipeTower::box_coordinates>> NeoWipeTower::get_local_z_reserve_boxes() const
{
    std::vector<std::vector<WipeTower::box_coordinates>> out;
    out.reserve(m_plan.size());

    for (size_t layer_idx = 0; layer_idx < m_plan.size(); ++layer_idx) {
        const WipeTowerInfo& layer = m_plan[layer_idx];
        std::vector<WipeTower::box_coordinates> layer_boxes;
        layer_boxes.reserve(layer.local_z_reserve_slot_count);

        if (layer.local_z_reserve_slot_count > 0 && layer.local_z_reserve_slot_depth > WT_EPSILON) {
            const float y_shift = layer.depth < m_wipe_tower_depth - m_perimeter_width ?
                (m_wipe_tower_depth - layer.depth - m_perimeter_width) / 2.f : 0.f;
            const float internal_angle = (layer_idx % 2 == 0) ? 180.f : 0.f;

            for (size_t slot_idx = 0; slot_idx < layer.local_z_reserve_slot_count; ++slot_idx) {
                const float slot_start = layer.toolchanges_depth() + float(slot_idx) * layer.local_z_reserve_slot_depth;
                const float width      = std::max(0.f, m_wipe_tower_width - 2.f * m_perimeter_width);
                const float height     = std::max(0.f, layer.local_z_reserve_slot_depth - m_perimeter_width);
                if (width <= WT_EPSILON || height <= WT_EPSILON)
                    continue;

                const Vec2f ld_unrotated(m_perimeter_width, slot_start + m_perimeter_width);
                const Vec2f rd_unrotated = ld_unrotated + Vec2f(width, 0.f);
                const Vec2f ru_unrotated = ld_unrotated + Vec2f(width, height);
                const Vec2f lu_unrotated = ld_unrotated + Vec2f(0.f, height);

                const Vec2f ld = rotate_local_z_reserve_point(ld_unrotated, m_wipe_tower_width, m_wipe_tower_depth, y_shift, internal_angle);
                const Vec2f rd = rotate_local_z_reserve_point(rd_unrotated, m_wipe_tower_width, m_wipe_tower_depth, y_shift, internal_angle);
                const Vec2f ru = rotate_local_z_reserve_point(ru_unrotated, m_wipe_tower_width, m_wipe_tower_depth, y_shift, internal_angle);
                const Vec2f lu = rotate_local_z_reserve_point(lu_unrotated, m_wipe_tower_width, m_wipe_tower_depth, y_shift, internal_angle);

                const float min_x = std::min({ld.x(), rd.x(), ru.x(), lu.x()});
                const float max_x = std::max({ld.x(), rd.x(), ru.x(), lu.x()});
                const float min_y = std::min({ld.y(), rd.y(), ru.y(), lu.y()});
                const float max_y = std::max({ld.y(), rd.y(), ru.y(), lu.y()});
                layer_boxes.emplace_back(Vec2f(min_x, min_y), max_x - min_x, max_y - min_y);
            }
        }

        out.emplace_back(std::move(layer_boxes));
    }

    return out;
}

Polygon NeoWipeTower::generate_rib_polygon(const WipeTower::box_coordinates& wt_box)
{
    auto get_current_layer_rib_len = [](float cur_height, float max_height, float max_len) -> float {
        return std::abs(max_height - cur_height) / max_height * max_len;
    };
    coord_t diagonal_width = scaled(m_rib_width) / 2;
    float   a = this->m_wipe_tower_width, b = this->m_wipe_tower_depth;
    Line    line_1(Point::new_scale(Vec2f{0, 0}), Point::new_scale(Vec2f{a, b}));
    Line    line_2(Point::new_scale(Vec2f{a, 0}), Point::new_scale(Vec2f{0, b}));
    float   diagonal_extra_length = std::max(0.f, m_rib_length - (float) unscaled(line_1.length())) / 2.f;
    diagonal_extra_length         = scaled(get_current_layer_rib_len(this->m_z_pos, this->m_wipe_tower_height, diagonal_extra_length));
    Point y_shift{0, scaled(this->m_y_shift)};

    line_1.extend(double(diagonal_extra_length));
    line_2.extend(double(diagonal_extra_length));
    line_1.translate(-y_shift);
    line_2.translate(-y_shift);

    Polygon poly_1 = generate_rectange(line_1, diagonal_width);
    Polygon poly_2 = generate_rectange(line_2, diagonal_width);
    Polygon poly;
    poly.points.push_back(Point::new_scale(wt_box.ld));
    poly.points.push_back(Point::new_scale(wt_box.rd));
    poly.points.push_back(Point::new_scale(wt_box.ru));
    poly.points.push_back(Point::new_scale(wt_box.lu));

    Polygons p_1_2 = union_({poly_1, poly_2, poly});
    // Polygon            res_poly = p_1_2.front();
    // for (auto &p : res_poly.points) res.push_back(unscale(p).cast<float>());
    /*if (p_1_2.front().points.size() != 16)
        std::cout << "error " << std::endl;*/
    return p_1_2.front();
}

// from plan_toolchange
NeoWipeTower::WipeTowerInfo::ToolChange NeoWipeTower::set_toolchange(int old_tool, int new_tool, float layer_height, float wipe_volume)
{
    float ramming_volume = m_semm
        ? 0.25f * std::accumulate(m_filpar[old_tool].ramming_speed.begin(), m_filpar[old_tool].ramming_speed.end(), 0.f)
        : m_filpar[old_tool].multitool_ramming_volume;
    float line_width = neotko_ram_base_width(size_t(old_tool)) * m_filpar[old_tool].ramming_line_width_multiplicator;
    float width = m_wipe_tower_width - m_perimeter_width - 2 * line_width;
    if (std::fabs(width) < EPSILON) {
        assert(false);
        return WipeTowerInfo::ToolChange(old_tool, new_tool);
    }
    float length_to_extrude = volume_to_length(ramming_volume, line_width, layer_height);

    // NEOTKO_NEOTOWER_TAG s310 — neotower_no_ramming (see plan_toolchange).
    bool  has_ramming     = !m_neo_no_ramming && (m_enable_filament_ramming || m_filpar[old_tool].multitool_ramming);
    float num_lines     = has_ramming ? std::max(1.0f, std::ceil(length_to_extrude / width)) : 0.f;
    float ramming_depth = num_lines * line_width * m_filpar[old_tool].ramming_step_multiplicator *
                          m_extra_spacing_ramming;
    float first_wipe_line = -(width * ((length_to_extrude / width) - int(length_to_extrude / width)) - width);
    float first_wipe_volume = length_to_volume(first_wipe_line, m_perimeter_width * m_extra_flow, layer_height);
    float wiping_depth = get_wipe_depth(wipe_volume - first_wipe_volume, layer_height,
        m_perimeter_width, m_extra_flow, m_extra_spacing_wipe, width);

    return WipeTowerInfo::ToolChange(old_tool, new_tool, ramming_depth + wiping_depth, ramming_depth, first_wipe_line, wipe_volume);
}

// NEOTKO_VNOZZLE_TAG — same as WipeTower2::neotko_vn_wall: a narrower tool closing the layer lays
// the wall as n = round(wide/narrow) loops of wide/n on the same centre line (same footprint).
// NEOTKO_VNOZZLE_TAG — a polyline shifted sideways by d (scaled units), vertex by vertex along the
// mitred normal (bisector). For the small offsets used here (±1/4 of a tower line) this follows
// the stock path, gap included; both signs are drawn, so orientation does not matter.
static Polyline neotko_shift_polyline(const Polyline& pl, double d)
{
    Polyline out;
    const size_t n = pl.points.size();
    if (n < 2) return pl;
    const bool closed = pl.points.front() == pl.points.back();
    auto nrm = [&](size_t a, size_t b) {
        Vec2d v = (pl.points[b] - pl.points[a]).cast<double>();
        const double L = v.norm();
        return L > 0. ? Vec2d(-v.y() / L, v.x() / L) : Vec2d(0., 0.);
    };
    for (size_t i = 0; i < n; ++i) {
        Vec2d nm;
        const bool has_prev = i > 0 || closed, has_next = i + 1 < n || closed;
        const size_t ip = i > 0 ? i - 1 : n - 2, in = i + 1 < n ? i + 1 : 1;
        if (has_prev && has_next) {
            const Vec2d a = nrm(ip, i), b = nrm(i, in);
            Vec2d m = a + b;
            const double c = m.norm();
            if (c < 1e-9) m = a; else m /= c;
            const double cosh = std::max(0.35, m.dot(a));   // mitre, capped (very sharp corners)
            nm = m / cosh;
        } else
            nm = has_next ? nrm(i, in) : nrm(ip, i);
        out.points.emplace_back((pl.points[i].cast<double>() + nm * d).cast<coord_t>());
    }
    return out;
}

bool NeoWipeTower::neotko_vn_wall(NeoWipeTowerWriter& writer, const Polylines& wall, float feedrate, float retract_length, float retract_speed)
{
    if (!m_neotko_vn || m_current_tool >= m_filpar.size() || wall.empty())
        return false;
    const float W   = m_perimeter_width;
    const float w_n = std::min(m_filpar[m_current_tool].nozzle_diameter * Narrow_Line_Ratio, m_perimeter_width);
    if (!(w_n > 0.f && w_n < W - WT_EPSILON))
        return false;
    // One line when the tool's own line fills most of the footprint (0.2 at 2 x nozzle = 0.4 on a 0.5
    // wall: a single bead centred on it, tolerant to the Rib wall moving between layers), else n.
    const int   n      = std::max(1, int(std::lround(W / w_n)));
    const float w_line = n == 1 ? w_n : W / float(n);
    const float h      = m_layer_height;
    const float a_wide = h * (W - h * (1.f - float(M_PI) / 4.f));
    const float a_line = h * (w_line - h * (1.f - float(M_PI) / 4.f));
    if (a_wide <= 0.f || a_line <= 0.f)
        return false;
    const float flow0 = writer.get_extrusion_flow();
    writer.set_extrusion_flow(flow0 * a_line / a_wide).change_analyzer_line_width(w_line);
    // The STOCK wall path ("Wall gap" included), shifted sideways: the same route as the wide
    // tool's wall, n lines side by side on its footprint (U1-C test03: offsetting the polygon and
    // re-cutting the gap left 4 mm chords across the Rib corners, in the air).
    for (int k = 0; k < n; ++k) {
        const double d = scaled<double>(-0.5f * W + w_line * (float(k) + 0.5f));
        Polylines pls;
        for (const Polyline& pl : wall) pls.push_back(std::abs(d) < 1. ? pl : neotko_shift_polyline(pl, d));
        writer.generate_path(pls, feedrate, retract_length, retract_speed, m_used_fillet);
    }
    writer.set_extrusion_flow(flow0).change_analyzer_line_width(W);
    return true;
}

Polygon NeoWipeTower::generate_support_rib_wall(NeoWipeTowerWriter&                 writer,
                                              const WipeTower::box_coordinates& wt_box,
                                              double                            feedrate,
                                              bool                              first_layer,
                                              bool                              rib_wall,
                                              bool                              extrude_perimeter,
                                              const std::vector<Vec2f>&         skip_points)
{
    float     retract_length = m_filpar[m_current_tool].retract_length;
    float     retract_speed  = m_filpar[m_current_tool].retract_speed * 60;
    Polygon   wall_polygon   = rib_wall ? generate_rib_polygon(wt_box) : generate_rectange_polygon(wt_box.ld, wt_box.ru);
    Polylines result_wall;
    Polygon   insert_skip_polygon;
    if (m_used_fillet) {
        if (!rib_wall && m_y_shift > EPSILON) // do nothing because the fillet will cause it to be suspended.
        {
        } else {
            wall_polygon           = rib_wall ? neo_rounding_polygon(wall_polygon) : wall_polygon; // rectangle_wall do nothing
            Polygon wt_box_polygon = generate_rectange_polygon(wt_box.ld, wt_box.ru);
            wall_polygon           = union_({wall_polygon, wt_box_polygon}).front();
        }
    }
    if (!extrude_perimeter)
        return wall_polygon;

    if (!skip_points.empty()) {
        result_wall = contrust_gap_for_skip_points(wall_polygon, skip_points, m_wipe_tower_width, 2.5 * m_perimeter_width,
                                                   insert_skip_polygon);
    } else {
        result_wall.push_back(to_polyline(wall_polygon));
        insert_skip_polygon = wall_polygon;
    }
    // NEOTKO_VNOZZLE_TAG — a narrower tool lays the wall as several of its own lines (see neotko_vn_wall).
    if (!(neotko_vn_wall(writer, result_wall, float(feedrate), retract_length, retract_speed)))
        writer.generate_path(result_wall, feedrate, retract_length, retract_speed, m_used_fillet);
    // if (m_cur_layer_id == 0) {
    //     BoundingBox bbox = get_extents(result_wall);
    //     m_rib_offset     = Vec2f(-unscaled<float>(bbox.min.x()), -unscaled<float>(bbox.min.y()));
    // }

    return insert_skip_polygon;
}

// This block creates the stabilization cone.
// First define a lambda to draw the rectangle with stabilization.
Polygon NeoWipeTower::generate_support_cone_wall(
    NeoWipeTowerWriter& writer, const WipeTower::box_coordinates& wt_box, double feedrate, bool infill_cone, float spacing,
    const std::vector<Vec2f>& skip_points, bool extrude_perimeter) // NEOTKO_NEOTOWER_TAG s102-g — extrude_perimeter added; skip_points (Snapmaker) kept
{
    const auto [R, support_scale] = get_wipe_tower_cone_base(m_wipe_tower_width, m_wipe_tower_height, m_wipe_tower_depth,
                                                             m_wipe_tower_cone_angle);

    double z = m_no_sparse_layers ?
                   (m_current_height + m_layer_info->height) :
                   m_layer_info->z; // the former should actually work in both cases, but let's stay on the safe side (the 2.6.0 is close)

    double r      = std::tan(Geometry::deg2rad(m_wipe_tower_cone_angle / 2.f)) * (m_wipe_tower_height - z);
    Vec2f  center = (wt_box.lu + wt_box.rd) / 2.;
    double w      = wt_box.lu.y() - wt_box.ld.y();
    enum Type { Arc, Corner, ArcStart, ArcEnd };

    // First generate vector of annotated point which form the boundary.
    std::vector<std::pair<Vec2f, Type>> pts = {{wt_box.ru, Corner}};
    if (double alpha_start = std::asin((0.5 * w) / r); !std::isnan(alpha_start) && r > 0.5 * w + 0.01) {
        for (double alpha = alpha_start; alpha < M_PI - alpha_start + 0.001; alpha += (M_PI - 2 * alpha_start) / 40.)
            pts.emplace_back(Vec2f(center.x() + r * std::cos(alpha) / support_scale, center.y() + r * std::sin(alpha)),
                             alpha == alpha_start ? ArcStart : Arc);
        pts.back().second = ArcEnd;
    }
    pts.emplace_back(wt_box.lu, Corner);
    pts.emplace_back(wt_box.ld, Corner);
    for (int i = int(pts.size()) - 3; i > 0; --i)
        pts.emplace_back(Vec2f(pts[i].first.x(), 2 * center.y() - pts[i].first.y()), i == int(pts.size()) - 3 ? ArcStart :
                                                                                     i == 1                   ? ArcEnd :
                                                                                                                Arc);
    pts.emplace_back(wt_box.rd, Corner);

    // Create a Polygon from the points.
    Polygon poly;
    for (const auto& [pt, tag] : pts)
        poly.points.push_back(Point::new_scale(pt));

    // NEOTKO_NEOTOWER_TAG s102-g — polygon-only mode for the synthetic sub-entry
    // frame guard (mirrors the rib variant's !extrude_perimeter early return).
    if (!extrude_perimeter)
        return poly;

    // Prepare polygons to be filled by infill.
    Polylines polylines;
    if (infill_cone && m_wipe_tower_width > 2 * spacing && m_wipe_tower_depth > 2 * spacing) {
        ExPolygons infill_areas;
        ExPolygon  wt_contour(poly);
        Polygon    wt_rectangle(
            Points{Point::new_scale(wt_box.ld), Point::new_scale(wt_box.rd), Point::new_scale(wt_box.ru), Point::new_scale(wt_box.lu)});
        wt_rectangle = offset(wt_rectangle, scale_(-spacing / 2.)).front();
        wt_contour   = offset_ex(wt_contour, scale_(-spacing / 2.)).front();
        infill_areas = diff_ex(wt_contour, wt_rectangle);
        if (infill_areas.size() == 2) {
            ExPolygon& bottom_expoly = infill_areas.front().contour.points.front().y() < infill_areas.back().contour.points.front().y() ?
                                           infill_areas[0] :
                                           infill_areas[1];
            std::unique_ptr<Fill> filler(Fill::new_from_type(ipMonotonicLine));
            filler->angle   = Geometry::deg2rad(45.f);
            filler->spacing = spacing;
            FillParams params;
            params.density = 1.f;
            Surface surface(stBottom, bottom_expoly);
            filler->bounding_box = get_extents(bottom_expoly);
            polylines            = filler->fill_surface(&surface, params);
            if (!polylines.empty()) {
                if (polylines.front().points.front().x() > polylines.back().points.back().x()) {
                    std::reverse(polylines.begin(), polylines.end());
                    for (Polyline& p : polylines)
                        p.reverse();
                }
            }
        }
    }

    // Build result polylines: wall (with gap if requested) + infill
    Polylines result_wall;
    Polygon   insert_skip_polygon;

    if (!skip_points.empty()) {
        result_wall = contrust_gap_for_skip_points(poly, skip_points, m_wipe_tower_width,
                                                   2.5 * m_perimeter_width, insert_skip_polygon);
    } else {
        result_wall.push_back(to_polyline(poly));
        insert_skip_polygon = poly;
    }

    // First layer cone infill (direct + mirrored = same behavior as two extrusions in original code)
    if (infill_cone && !polylines.empty()) {
        result_wall.insert(result_wall.end(), polylines.begin(), polylines.end());
        for (const Polyline& line : polylines) {
            Polyline mirrored;
            for (const Point& p : line.points)
                mirrored.points.push_back(
                    Point::new_scale(center - (unscale(p).cast<float>() - center)));
            result_wall.push_back(mirrored);
        }
    }

    float retract_length = m_filpar[m_current_tool].retract_length;
    float retract_speed  = m_filpar[m_current_tool].retract_speed * 60;
    // NEOTKO_VNOZZLE_TAG — a narrower tool lays the wall as several of its own lines (see neotko_vn_wall).
    if (!(!(infill_cone && !polylines.empty()) && neotko_vn_wall(writer, result_wall, float(feedrate), retract_length, retract_speed)))
        writer.generate_path(result_wall, feedrate, retract_length, retract_speed, m_used_fillet);

    return insert_skip_polygon;
}
} // namespace Slic3r
