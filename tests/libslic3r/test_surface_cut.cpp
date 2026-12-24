// NEOTKO_SURFACECUT_TAG (22-dic-2026) — Surface Cut on real objects: parts, painting, scale, mirror and copies.
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
using Catch::Approx;

#include "libslic3r/Geometry.hpp"
#include "libslic3r/Model.hpp"
#include "libslic3r/SurfaceCut.hpp"
#include "libslic3r/TriangleSelector.hpp"

#include <iostream>

using namespace Slic3r;

static double painted_area(const ModelObject &o, EnforcerBlockerType state)   // on the bed, first instance
{
    double a = 0.;
    for (const ModelVolume *v : o.volumes) {
        if (v->mmu_segmentation_facets.empty()) continue;
        const indexed_triangle_set its = v->mmu_segmentation_facets.get_facets(*v, state);
        const Transform3d m = o.instances.front()->get_matrix() * v->get_matrix();
        for (const auto &f : its.indices) {
            const Vec3d p0 = m * its.vertices[f[0]].cast<double>(), p1 = m * its.vertices[f[1]].cast<double>(), p2 = m * its.vertices[f[2]].cast<double>();
            a += 0.5 * (p1 - p0).cross(p2 - p0).norm();
        }
    }
    return a;
}
static double solid_volume(const ModelObject &o)
{
    double s = 0.;
    for (const ModelVolume *v : o.volumes)
        if (v->is_model_part())
            s += std::abs(its_volume(v->mesh().its) * (o.instances.front()->get_matrix() * v->get_matrix()).linear().determinant());
    return s;
}

// A post (filament 1, painted red above z = 40) with a ball inside it (filament 2) that the cut also crosses.
static ModelObject *post(Model &model, const Vec3d &scale, const Vec3d &mirror)
{
    ModelObject *o = model.add_object();
    o->name = "post";
    ModelVolume *a = o->add_volume(TriangleMesh(its_make_cylinder(20., 60., PI / 60.)), ModelVolumeType::MODEL_PART, false);
    a->name = "skin";
    a->config.set_key_value("extruder", new ConfigOptionInt(1));
    TriangleSelector sel(a->mesh());
    sel.resample([](const Vec3f &p) {
        TriangleSelector::SampledState s;
        if (p.z() > 40.f && p.head<2>().norm() > 19.f) s.state = EnforcerBlockerType::Extruder2;
        return s;
    }, 0.3f);
    a->mmu_segmentation_facets.set(sel);
    ModelVolume *b = o->add_volume(TriangleMesh(its_make_sphere(8., PI / 24.)), ModelVolumeType::MODEL_PART, false);
    b->name = "ball";
    b->config.set_key_value("extruder", new ConfigOptionInt(2));
    b->set_offset(Vec3d(0., 0., 30.));
    for (int i = 0; i < 2; ++i) {
        ModelInstance *n = o->add_instance();
        n->set_offset(Vec3d(100. + 80. * i, 50., 20.));
        n->set_rotation(Vec3d(0.3, 0.2, 0.5 + i));
        n->set_scaling_factor(scale);
        n->set_mirror(mirror);
    }
    return o;
}

static NeoCut::Joint plain()   // the thinnest cap and one hexagonal pin, as the first version had
{
    NeoCut::Joint j;
    j.shape = NeoCut::Shape::Curved; j.connector = NeoCut::Connector::Pin; j.count = 1; j.size = 6.; j.length = 5.; j.gap = 0.;
    return j;
}

static NeoCut::Curve ring(const NeoCut::Source &s, double z, const Vec3d &n)
{
    std::string       err;
    NeoCut::Curve c;
    c.path = s.ring(Vec3d(0., 0., z), n, Vec3d(20., 0., z), err);
    INFO(err);
    REQUIRE(c.path.clicks.size() >= 8);
    return c;
}

TEST_CASE("Surface Cut keeps shape, parts, painting and copies", "[SurfaceCut]")
{
    for (const Vec3d &scale : { Vec3d(1., 1., 1.), Vec3d(1.5, 0.8, 1.2) })
        for (const Vec3d &mirror : { Vec3d(1., 1., 1.), Vec3d(-1., 1., 1.) }) {
            Model        model;
            ModelObject *o = post(model, scale, mirror);
            const double volume = solid_volume(*o), red = painted_area(*o, EnforcerBlockerType::Extruder2);
            REQUIRE(red > 100.);
            const NeoCut::Source source(*o, 0);
            NeoCut::Joint        joint = plain();
            joint.connector = NeoCut::Connector::None;
            const std::vector<NeoCut::Curve> curves{ ring(source, 30., Vec3d(0.1, 0., 1.).normalized()), ring(source, 48., Vec3d(0., 0.05, 1.).normalized()) };
            const NeoCut::Preview p = source.preview(curves, joint);
            INFO("scale " << scale.transpose() << " mirror " << mirror.transpose() << " error '" << p.error << "'");
            for (const auto &w : p.warnings) UNSCOPED_INFO(w.text);
            REQUIRE(p.ok);
            REQUIRE_FALSE(p.serious());
            CHECK(p.open_edges == 0);
            CHECK(p.volumes.size() == 3);

            Model       out;
            std::string err;
            REQUIRE(NeoCut::cut(*o, 0, curves, joint, false, false, true, out, err));
            REQUIRE(out.objects.size() == 3);
            double v = 0., r = 0.;
            size_t skins = 0, balls = 0;
            for (size_t inst = 0; inst < 2; ++inst) {
                BoundingBoxf3 all;
                for (ModelObject *q : out.objects) all.merge(q->instance_bounding_box(inst));
                const BoundingBoxf3 was = o->instance_bounding_box(inst);
                CHECK((all.min - was.min).norm() < 1e-3);
                CHECK((all.max - was.max).norm() < 1e-3);
            }
            for (ModelObject *q : out.objects) {
                v += solid_volume(*q);
                r += painted_area(*q, EnforcerBlockerType::Extruder2);
                for (const ModelVolume *x : q->volumes) {
                    CHECK(its_num_open_edges(x->mesh().its) == 0);
                    CHECK(x->extruder_id() == (x->name == "ball" ? 2 : 1));
                    (x->name == "ball" ? balls : skins)++;
                }
            }
            CHECK(skins == 3);
            CHECK(balls == 2);
            CHECK(v == Approx(volume).epsilon(1e-4));
            CHECK(r == Approx(red).epsilon(0.03));
            std::cout << "scale " << scale.transpose() << " mirror " << mirror.x() << ": volume " << volume << " -> " << v << ", red " << red << " -> " << r << ", " << p.ms << " ms\n";
        }
}

TEST_CASE("Surface Cut connectors measure what they say and pieces can be parts", "[SurfaceCut]")
{
    Model        model;
    ModelObject *o = post(model, Vec3d(2., 2., 2.), Vec3d(1., 1., 1.));
    o->volumes.pop_back();   // without the ball
    const NeoCut::Source source(*o, 0);
    NeoCut::Joint        joint = plain();
    joint.sides = 24;
    NeoCut::Curve c = ring(source, 30., Vec3d(0., 0., 1.));
    const NeoCut::Preview p = source.preview({ c }, joint);
    REQUIRE(p.ok);
    REQUIRE(p.sites.size() == 1);
    CHECK(p.sites.front().fits);
    // 6 mm across on the bed, although the object is twice its size: 3 mm in its own frame.
    BoundingBoxf3 b = bounding_box(p.pins);
    CHECK(b.size().x() == Approx(3.).epsilon(0.02));
    CHECK(b.size().z() == Approx(2.5).epsilon(0.02));

    c.by_hand = true;
    c.sites   = { Vec3d(8., 0., 30.), Vec3d(-8., 3., 30.) };
    Model       out;
    std::string err;
    joint.connector = NeoCut::Connector::Dowel;
    REQUIRE(NeoCut::cut(*o, 0, { c }, joint, true, false, true, out, err));
    REQUIRE(out.objects.size() == 3);   // the object with its two parts, two loose dowels
    CHECK(out.objects[0]->volumes.size() == 2);
    CHECK(out.objects[0]->instances.size() == 2);
    CHECK(out.objects[1]->instances.size() == 1);
    CHECK(out.objects[1]->raw_mesh_bounding_box().size().z() == Approx(10.).epsilon(0.01));

    Model none;
    CHECK_FALSE(NeoCut::cut(*o, 0, {}, joint, false, false, true, none, err));
    CHECK(none.objects.empty());
}

TEST_CASE("Surface Cut flat base: the piece lies on it, with clips", "[SurfaceCut]")
{
    for (const NeoCut::Connector con : { NeoCut::Connector::Clip, NeoCut::Connector::Snap, NeoCut::Connector::FlippedSnap }) {
        Model        model;
        ModelObject *o = model.add_object();
        o->name = "post";
        o->add_volume(TriangleMesh(its_make_cylinder(20., 80., PI / 60.)), ModelVolumeType::MODEL_PART, false);
        ModelInstance *n = o->add_instance();
        n->set_offset(Vec3d(100., 50., 0.));
        const NeoCut::Source source(*o, 0);
        const NeoCut::Curve  c = ring(source, 50., Vec3d(0.5, 0., 1.).normalized());
        NeoCut::Joint        joint;   // as it opens: easy print, clip, as many as it asks for
        joint.connector = con;
        const NeoCut::Preview p = source.preview({ c }, joint);
        for (const auto &w : p.warnings) UNSCOPED_INFO(w.text);
        REQUIRE(p.ok);
        CHECK_FALSE(p.serious());
        CHECK(p.open_edges == 0);
        REQUIRE(p.bases.size() == 1);
        CHECK(p.bases[0].flat);
        CHECK(p.laid == (con == NeoCut::Connector::FlippedSnap ? 0 : 1));   // its own pins stick out of the base
        REQUIRE(p.sites.size() >= 1);
        CHECK(p.sites[0].fits);
        CHECK(p.sites[0].strain > 0.3);
        CHECK(p.sites[0].strain < 2.);
        Model       out;
        std::string err;
        REQUIRE(NeoCut::cut(*o, 0, { c }, joint, false, true, true, out, err));
        CHECK(out.objects.size() == 2 + (con == NeoCut::Connector::Clip ? p.sites.size() : 0));
        size_t laid = 0;
        for (ModelObject *q : out.objects) {
            const Transform3d m = q->instances.front()->get_matrix() * q->volumes.front()->get_matrix();
            const indexed_triangle_set &its = q->volumes.front()->mesh().its;
            CHECK(its_num_open_edges(its) == 0);
            double low = 1e9, flat = 0.;
            for (const auto &v : its.vertices) low = std::min(low, (m * v.cast<double>()).z());
            for (const auto &f : its.indices) {
                const Vec3d a = m * its.vertices[f[0]].cast<double>(), b = m * its.vertices[f[1]].cast<double>(), d = m * its.vertices[f[2]].cast<double>();
                if (std::max({ a.z(), b.z(), d.z() }) < low + 0.02) flat += 0.5 * (b - a).cross(d - a).norm();
            }
            laid += flat > 0.8 * p.bases[0].area - 200.;
        }
        CHECK(laid >= (con == NeoCut::Connector::FlippedSnap ? 1 : 2));   // what stays has its own foot
        std::cout << "flat base " << p.bases[0].area << " mm2, depth " << p.bases[0].depth << ", " << p.sites.size() << " connectors, arm " << p.sites[0].strain << " %, " << p.ms << " ms\n";
    }
}

TEST_CASE("Surface Cut magnets: a round hole on both sides, and nothing loose", "[SurfaceCut]")
{
    for (const int count : { 0, 1, 3 }) {
        Model        model;
        ModelObject *o = model.add_object();
        o->name = "post";
        o->add_volume(TriangleMesh(its_make_cylinder(20., 80., PI / 60.)), ModelVolumeType::MODEL_PART, false);
        o->add_instance()->set_offset(Vec3d(100., 50., 0.));
        const NeoCut::Source source(*o, 0);
        const NeoCut::Curve  c = ring(source, 50., Vec3d(0., 0., 1.));
        NeoCut::Joint        joint;
        joint.connector = NeoCut::Connector::Magnet;
        joint.count     = count;
        const NeoCut::Preview p = source.preview({ c }, joint);
        for (const auto &w : p.warnings) UNSCOPED_INFO(w.text);
        REQUIRE(p.ok);
        CHECK_FALSE(p.serious());
        CHECK(p.open_edges == 0);
        CHECK(p.laid == 1);
        CHECK(p.sites.size() == (count == 0 ? 3 : size_t(count)));   // the guide pin and the dot are not sites
        CHECK(p.sites[0].size == Approx(6.));
        CHECK(p.sites[0].length == Approx(3.));
        Model       out;
        std::string err;
        REQUIRE(NeoCut::cut(*o, 0, { c }, joint, false, true, true, out, err));
        CHECK(out.objects.size() == 2);
        for (const ModelObject *q : out.objects)
            CHECK(its_num_open_edges(q->volumes.front()->mesh().its) == 0);
    }
    // Too big for the object: the next one on sale, and it says so.
    Model        model;
    ModelObject *o = model.add_object();
    o->add_volume(TriangleMesh(its_make_cylinder(5., 40., PI / 60.)), ModelVolumeType::MODEL_PART, false);
    o->add_instance();
    const NeoCut::Source source(*o, 0);
    std::string          err;
    NeoCut::Curve        c;
    c.path = source.ring(Vec3d(0., 0., 20.), Vec3d(0., 0., 1.), Vec3d(5., 0., 20.), err);
    NeoCut::Joint joint;
    joint.connector = NeoCut::Connector::Magnet;
    joint.magnet_d  = 10.;
    const NeoCut::Preview p = source.preview({ c }, joint);
    REQUIRE(p.ok);
    REQUIRE(p.sites.size() == 1);
    CHECK(p.sites[0].fits);
    CHECK(p.sites[0].size <= 6.);
    bool said = false;
    for (const auto &w : p.warnings) said |= w.text.find("smaller magnet") != std::string::npos;
    CHECK(said);
}
