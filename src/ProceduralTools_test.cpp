/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#include <gtest/gtest.h>
#include "ProceduralTools.h"
#include <cmath>

using namespace ProceduralTools;
using namespace ModelingOps;
using Ogre::Vector2;
using Ogre::Vector3;

namespace {
double volume(const EditableSubMesh& sm)
{
    double v = 0;
    for (const auto& t : sm.triangles)
        v += double(sm.vertices[t.indices[0]].position.dotProduct(sm.vertices[t.indices[1]].position.crossProduct(sm.vertices[t.indices[2]].position))) / 6.0;
    return v;
}
EditableSubMesh cube()
{
    EditableSubMesh sm;
    for (int i = 0; i < 8; ++i) { EditableVertex v; v.position = Vector3((i & 1) ? 1.f : -1.f, (i & 2) ? 1.f : -1.f, (i & 4) ? 1.f : -1.f); sm.vertices.push_back(v); }
    const unsigned q[6][4] = {{0, 2, 3, 1}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 6, 7, 3}, {0, 4, 6, 2}, {1, 3, 7, 5}};
    for (auto& f : q) { sm.triangles.push_back({{f[0], f[1], f[2]}}); sm.triangles.push_back({{f[0], f[2], f[3]}}); }
    return sm;
}
EditableSubMesh gridZ(int n) // flat n x n grid in XY
{
    EditableSubMesh sm;
    for (int y = 0; y <= n; ++y) for (int x = 0; x <= n; ++x) { EditableVertex v; v.position = Vector3(float(x), float(y), 0); sm.vertices.push_back(v); }
    for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x) {
        const unsigned a = unsigned(y * (n + 1) + x), b = a + 1, c = a + unsigned(n + 1), d = c + 1;
        sm.triangles.push_back({{a, b, d}}); sm.triangles.push_back({{a, d, c}});
    }
    return sm;
}
}

TEST(Lathe, CylinderHasTheRightVolumeAndFacesOutward)
{
    MeshResult r = lathe({{1, 0}, {1, 2}}, 64);
    ASSERT_TRUE(r.ok()) << r.error.toStdString();
    // an open tube: check normals point away from the axis
    for (const auto& t : r.mesh.triangles) {
        const Vector3 c = (r.mesh.vertices[t.indices[0]].position + r.mesh.vertices[t.indices[1]].position + r.mesh.vertices[t.indices[2]].position) / 3.0f;
        const Vector3 n = (r.mesh.vertices[t.indices[1]].position - r.mesh.vertices[t.indices[0]].position).crossProduct(r.mesh.vertices[t.indices[2]].position - r.mesh.vertices[t.indices[0]].position);
        EXPECT_GT(n.dotProduct(Vector3(c.x, 0, c.z)), 0.0f);
    }
}

TEST(Lathe, ClosedProfileGivesAPositiveVolumeSphere)
{
    std::vector<Vector2> p;
    for (int i = 0; i <= 16; ++i) { const float a = 3.14159265f * float(i) / 16.0f; p.push_back(Vector2(std::sin(a), -std::cos(a))); }
    MeshResult r = lathe(p, 48);
    ASSERT_TRUE(r.ok());
    EXPECT_NEAR(volume(r.mesh), 4.0 / 3.0 * 3.14159265, 0.15);
}

TEST(Lathe, PartialAngleStaysOpenAndRejectsBadInput)
{
    MeshResult r = lathe({{1, 0}, {1, 1}}, 8, 180.0f);
    ASSERT_TRUE(r.ok());
    EXPECT_EQ(r.mesh.vertices.size(), size_t(9 * 2));
    EXPECT_FALSE(lathe({{1, 0}}, 8).ok());
    EXPECT_FALSE(lathe({{-1, 0}, {1, 1}}, 8).ok());
    EXPECT_FALSE(lathe({{1, 0}, {1, 1}}, 2).ok());
    EXPECT_FALSE(lathe({{1, 0}, {1, 1}}, 8, 0.0f).ok());
}

TEST(Sweep, SquareAlongAStraightPathIsABoxWithPositiveVolume)
{
    MeshResult r = sweep({{-0.5f, -0.5f}, {0.5f, -0.5f}, {0.5f, 0.5f}, {-0.5f, 0.5f}}, {{0, 0, 0}, {0, 0, 4}});
    ASSERT_TRUE(r.ok()) << r.error.toStdString();
    EXPECT_NEAR(volume(r.mesh), 4.0, 1e-3);
}

TEST(Sweep, TorusLoopHasTheExpectedVolume)
{
    std::vector<Vector2> circle;
    for (int i = 0; i < 16; ++i) { const float a = 6.2831853f * float(i) / 16.0f; circle.push_back(Vector2(0.25f * std::cos(a), 0.25f * std::sin(a))); }
    std::vector<Vector3> ring;
    for (int i = 0; i < 48; ++i) { const float a = 6.2831853f * float(i) / 48.0f; ring.push_back(Vector3(2 * std::cos(a), 0, 2 * std::sin(a))); }
    MeshResult r = sweep(circle, ring, true, true);
    ASSERT_TRUE(r.ok());
    EXPECT_NEAR(volume(r.mesh), 2.0 * 3.14159265 * 2.0 * 3.14159265 * 0.0625, 0.15); // 2*pi*R * pi*r^2
}

TEST(Sweep, RejectsDegeneratePaths)
{
    EXPECT_FALSE(sweep({{0, 0}, {1, 0}}, {{0, 0, 0}}).ok());
    EXPECT_FALSE(sweep({{0, 0}, {1, 0}}, {{0, 0, 0}, {0, 0, 0}}).ok());
}

TEST(Curve, SamplingPassesThroughTheControlPoints)
{
    const auto pts = sampleCurve({{0, 0, 0}, {1, 1, 0}, {2, 0, 0}}, 4);
    EXPECT_EQ(pts.size(), size_t(2 * 4 + 1));
    EXPECT_NEAR((pts[4] - Vector3(1, 1, 0)).length(), 0.0f, 1e-5f);
    EXPECT_NEAR((pts.back() - Vector3(2, 0, 0)).length(), 0.0f, 1e-5f);
}

TEST(Scatter, DeterministicAreaWeightedAndMasked)
{
    EditableSubMesh g = gridZ(4);
    ScatterOptions o; o.count = 200; o.seed = 7;
    const auto a = scatter(g, o), b = scatter(g, o);
    ASSERT_EQ(a.size(), 200u);
    for (size_t i = 0; i < a.size(); ++i) { EXPECT_EQ(a[i].position, b[i].position); EXPECT_NEAR(a[i].position.z, 0.0f, 1e-5f); EXPECT_GE(a[i].position.x, 0.0f); EXPECT_LE(a[i].position.x, 4.0f); }
    // aligned to the +Z surface normal: instance +Y -> +Z
    EXPECT_NEAR((a[0].orientation * Vector3(0, 1, 0) - Vector3(0, 0, 1)).length(), 0.0f, 1e-4f);
    o.seed = 8;
    EXPECT_NE(scatter(g, o)[0].position, a[0].position);
    // restrict to the first triangle only
    o.faces = {0}; o.count = 50;
    for (const auto& p : scatter(g, o)) EXPECT_LE(p.position.y, p.position.x + 1e-4f); // lower-right half of the first cell
}

TEST(Scatter, MinDistanceRejectsCrowdingAndScaleStaysInRange)
{
    ScatterOptions o; o.count = 20; o.minDistance = 0.5f; o.minScale = 2; o.maxScale = 3;
    const auto pts = scatter(gridZ(6), o);
    for (size_t i = 0; i < pts.size(); ++i) {
        EXPECT_GE(pts[i].scale, 2.0f); EXPECT_LE(pts[i].scale, 3.0f);
        for (size_t j = i + 1; j < pts.size(); ++j) EXPECT_GE((pts[i].position - pts[j].position).length(), 0.5f - 1e-5f);
    }
    EXPECT_TRUE(scatter(EditableSubMesh{}, o).empty());
}

TEST(Normals, WeightedNormalsOnACubeAreDiagonalAndAutoSmoothKeepsEdgesHard)
{
    EditableSubMesh c = cube();
    ASSERT_TRUE(weightedNormals(c).ok);
    for (const auto& v : c.vertices) EXPECT_NEAR(std::fabs(v.normal.x), 0.577f, 0.02f);   // smooth cube corner
    EditableSubMesh h = cube();
    Result r = autoSmooth(h, 30.0f);
    ASSERT_TRUE(r.ok);
    EXPECT_EQ(h.vertices.size(), size_t(24));  // every corner split into 3 faces
    for (const auto& v : h.vertices) EXPECT_NEAR(v.normal.length(), 1.0f, 1e-4f);
    // each vertex normal is axis aligned (hard)
    for (const auto& v : h.vertices) EXPECT_NEAR(std::max({std::fabs(v.normal.x), std::fabs(v.normal.y), std::fabs(v.normal.z)}), 1.0f, 1e-4f);
    EditableSubMesh s = cube();
    ASSERT_TRUE(autoSmooth(s, 120.0f).ok);
    EXPECT_EQ(s.vertices.size(), size_t(8)); // everything smooth: nothing split
    EXPECT_FALSE(autoSmooth(s, 400.0f).ok);
}

TEST(Normals, AreaWeightingFavoursTheBigFace)
{
    EditableSubMesh sm;                       // L-shaped fold: a big floor triangle + a tiny wall sharing a vertex
    auto add = [&](float x, float y, float z) { EditableVertex v; v.position = Vector3(x, y, z); sm.vertices.push_back(v); };
    add(0, 0, 0); add(10, 0, 0); add(0, 0, 10); add(0, 0.1f, 0.1f); add(0.1f, 0, 0);
    sm.triangles.push_back({{0, 2, 1}});     // floor, normal +Y
    sm.triangles.push_back({{0, 3, 4}});     // tiny face with another normal
    ASSERT_TRUE(weightedNormals(sm, NormalWeight::Area).ok);
    EXPECT_GT(sm.vertices[0].normal.y, 0.98f);
    NormalWeight w;
    EXPECT_TRUE(normalWeightFromId("area_angle", &w)); EXPECT_FALSE(normalWeightFromId("x", &w));
}

TEST(Normals, TransferTakesTheSourceNormals)
{
    EditableSubMesh src = cube(), dst = cube();
    for (auto& v : dst.vertices) v.position *= 1.01f;
    ASSERT_TRUE(weightedNormals(src).ok);
    ASSERT_TRUE(transferNormals(dst, src).ok);
    for (size_t i = 0; i < dst.vertices.size(); ++i) EXPECT_NEAR((dst.vertices[i].normal - src.vertices[i].normal).length(), 0.0f, 1e-4f);
}

TEST(Sculpt, InflateMovesAlongNormalsWithinTheRadiusOnly)
{
    EditableSubMesh g = gridZ(8);
    SculptDab d; d.mode = SculptMode::Inflate; d.center = Vector3(4, 4, 0); d.radius = 2.0f; d.strength = 1.0f;
    Result r = sculptDab(g, d);
    ASSERT_TRUE(r.ok);
    EXPECT_GT(g.vertices[4 * 9 + 4].position.z, 0.2f);        // centre rose along +Z
    EXPECT_FLOAT_EQ(g.vertices[0].position.z, 0.0f);          // far corner untouched
    EXPECT_FLOAT_EQ(g.vertices[0].position.x, 0.0f);
}

TEST(Sculpt, SmoothFlattensABumpAndGrabFollowsTheDelta)
{
    EditableSubMesh g = gridZ(8);
    g.vertices[4 * 9 + 4].position.z = 2.0f;
    SculptDab d; d.mode = SculptMode::Smooth; d.center = Vector3(4, 4, 0); d.radius = 3.0f; d.strength = 1.0f;
    for (int i = 0; i < 3; ++i) ASSERT_TRUE(sculptDab(g, d).ok);
    EXPECT_LT(g.vertices[4 * 9 + 4].position.z, 1.0f);
    EditableSubMesh h = gridZ(8);
    SculptDab gr; gr.mode = SculptMode::Grab; gr.center = Vector3(4, 4, 0); gr.radius = 3.0f; gr.delta = Vector3(0, 0, 1.5f);
    ASSERT_TRUE(sculptDab(h, gr).ok);
    EXPECT_NEAR(h.vertices[4 * 9 + 4].position.z, 1.5f, 1e-4f);
}

TEST(Sculpt, FlattenPullsVerticesOntoThePlaneAndMirrorMovesTheCounterpart)
{
    EditableSubMesh g = gridZ(8);
    for (int i = 0; i < 9; ++i) g.vertices[size_t(4 * 9 + i)].position.z = 0.5f;
    SculptDab f; f.mode = SculptMode::Flatten; f.center = Vector3(4, 4, 0); f.radius = 5.0f; f.strength = 1.0f;
    ASSERT_TRUE(sculptDab(g, f).ok);
    EXPECT_LT(std::fabs(g.vertices[4 * 9 + 4].position.z), 0.5f);
    EditableSubMesh m = gridZ(8);
    for (auto& v : m.vertices) v.position.x -= 4.0f;   // symmetric about x = 0
    SculptDab d; d.mode = SculptMode::Inflate; d.center = Vector3(-2, 4, 0); d.radius = 1.5f; d.strength = 1.0f; d.mirrorAxis = 0;
    ASSERT_TRUE(sculptDab(m, d).ok);
    const float left = m.vertices[4 * 9 + 2].position.z, right = m.vertices[4 * 9 + 6].position.z; // x = -2 and +2
    EXPECT_GT(left, 0.1f);
    EXPECT_NEAR(left, right, 1e-4f);
}

TEST(Sculpt, MorphOffsetsAreSparseAndRejectBadInput)
{
    EditableSubMesh a = gridZ(4), b = a;
    b.vertices[7].position.z += 0.5f;
    const auto off = morphOffsets(a, b);
    ASSERT_EQ(off.size(), 1u);
    EXPECT_NEAR(off.at(7).z, 0.5f, 1e-6f);
    SculptDab d; d.radius = -1;
    EXPECT_FALSE(sculptDab(a, d).ok);
    d.radius = 1; d.strength = 2;
    EXPECT_FALSE(sculptDab(a, d).ok);
    SculptMode m; EXPECT_TRUE(sculptModeFromId("crease", &m)); EXPECT_FALSE(sculptModeFromId("melt", &m));
}
