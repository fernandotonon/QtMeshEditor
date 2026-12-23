/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#include <gtest/gtest.h>
#include "TextMesh.h"

#include <cmath>
#include <map>
#include <tuple>

using namespace TextMesh;
using Ogre::Vector2;

namespace {
Contour rect(float x0, float y0, float x1, float y1, bool ccw = true)
{
    Contour c = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
    if (!ccw) std::reverse(c.begin(), c.end());
    return c;
}
float triArea(const Triangulation& t)
{
    float a = 0;
    for (size_t i = 0; i + 2 < t.indices.size(); i += 3) {
        const Vector2 &p = t.points[t.indices[i]], &q = t.points[t.indices[i + 1]], &r = t.points[t.indices[i + 2]];
        const float s = ((q.x - p.x) * (r.y - p.y) - (q.y - p.y) * (r.x - p.x)) * 0.5f;
        EXPECT_GT(s, 0.0f) << "triangle " << i / 3 << " is not counter-clockwise";
        a += s;
    }
    return a;
}
Contour circle(float cx, float cy, float r, int n = 24, bool ccw = true)
{
    Contour c;
    for (int i = 0; i < n; ++i) { const float a = 6.2831853f * float(i) / float(n); c.push_back({cx + r * std::cos(a), cy + r * std::sin(a)}); }
    if (!ccw) std::reverse(c.begin(), c.end());
    return c;
}

// Closed + consistently oriented? Every directed edge (by welded position) must meet its reverse exactly once.
bool closedAndOriented(const EditableSubMesh& m, float* volume)
{
    auto key = [](const Ogre::Vector3& p) {
        return std::make_tuple(long(std::lround(p.x * 1e4f)), long(std::lround(p.y * 1e4f)), long(std::lround(p.z * 1e4f)));
    };
    std::map<std::tuple<long, long, long>, int> ids;
    auto id = [&](const Ogre::Vector3& p) { return ids.emplace(key(p), int(ids.size())).first->second; };
    std::map<std::pair<int, int>, int> edges;
    double vol = 0;
    for (const EditableTriangle& t : m.triangles) {
        const Ogre::Vector3 &a = m.vertices[t.indices[0]].position, &b = m.vertices[t.indices[1]].position, &c = m.vertices[t.indices[2]].position;
        vol += double(a.dotProduct(b.crossProduct(c))) / 6.0;
        const int ia = id(a), ib = id(b), ic = id(c);
        if (ia == ib || ib == ic || ia == ic) continue; // degenerate sliver (none expected)
        ++edges[{ia, ib}]; ++edges[{ib, ic}]; ++edges[{ic, ia}];
    }
    *volume = float(vol);
    int bad = 0;
    for (const auto& kv : edges)
        if (kv.second != 1 || edges.count({kv.first.second, kv.first.first}) != 1) {
            if (bad++ < 4) ADD_FAILURE() << "edge " << kv.first.first << "->" << kv.first.second << " x" << kv.second
                                         << ", reverse x" << (edges.count({kv.first.second, kv.first.first}) ? edges.at({kv.first.second, kv.first.first}) : 0);
        }
    return bad == 0;
}
} // namespace

TEST(TextMesh, SquareBecomesTwoTriangles)
{
    const Triangulation t = triangulate({rect(0, 0, 2, 1)});
    ASSERT_TRUE(t.ok());
    EXPECT_EQ(t.indices.size(), 6u);
    EXPECT_NEAR(triArea(t), 2.0f, 1e-5f);
    EXPECT_EQ(t.shapes, 1);
    EXPECT_EQ(t.holes, 0);
}

TEST(TextMesh, ClockwiseInputIsAccepted)
{
    EXPECT_NEAR(triArea(triangulate({rect(0, 0, 2, 1, false)})), 2.0f, 1e-5f);
}

TEST(TextMesh, RingKeepsItsHole)
{
    // 4x4 square with a 2x2 hole: area 16 - 4 = 12; no triangle may cover the hole
    const Triangulation t = triangulate({rect(0, 0, 4, 4), rect(1, 1, 3, 3, false)});
    ASSERT_TRUE(t.ok()) << t.error.toStdString();
    EXPECT_EQ(t.holes, 1);
    EXPECT_NEAR(triArea(t), 12.0f, 1e-3f);
    for (size_t i = 0; i + 2 < t.indices.size(); i += 3) {
        const Vector2 c = (t.points[t.indices[i]] + t.points[t.indices[i + 1]] + t.points[t.indices[i + 2]]) / 3.0f;
        EXPECT_FALSE(c.x > 1.01f && c.x < 2.99f && c.y > 1.01f && c.y < 2.99f) << "triangle centroid inside the hole";
    }
}

TEST(TextMesh, HoleWindingDoesNotMatter)
{
    // same ring with the hole given counter-clockwise: nesting decides, not orientation
    EXPECT_NEAR(triArea(triangulate({rect(0, 0, 4, 4), rect(1, 1, 3, 3, true)})), 12.0f, 1e-3f);
}

TEST(TextMesh, TwoHolesLikeTheLetterB)
{
    const Triangulation t = triangulate({rect(0, 0, 4, 8), rect(1, 1, 3, 3, false), rect(1, 4.5f, 3, 7, false)});
    ASSERT_TRUE(t.ok()) << t.error.toStdString();
    EXPECT_EQ(t.holes, 2);
    EXPECT_NEAR(triArea(t), 32.0f - 4.0f - 5.0f, 1e-3f);
}

TEST(TextMesh, IslandInsideAHoleIsItsOwnShape)
{
    // ring with a solid dot in the middle of the hole (like the inner part of an "@")
    const Triangulation t = triangulate({rect(0, 0, 10, 10), rect(2, 2, 8, 8, false), rect(4, 4, 6, 6)});
    ASSERT_TRUE(t.ok()) << t.error.toStdString();
    EXPECT_EQ(t.shapes, 2);
    EXPECT_EQ(t.holes, 1);
    EXPECT_NEAR(triArea(t), 100.0f - 36.0f + 4.0f, 1e-3f);
}

TEST(TextMesh, CurvedOutlineWithHole)
{
    const Triangulation t = triangulate({circle(0, 0, 5), circle(0, 0, 2, 16, false)});
    ASSERT_TRUE(t.ok()) << t.error.toStdString();
    const float outer = std::fabs(signedArea(circle(0, 0, 5))), inner = std::fabs(signedArea(circle(0, 0, 2, 16)));
    EXPECT_NEAR(triArea(t), outer - inner, 1e-2f);
}

TEST(TextMesh, ConcaveShape)
{
    // an "L"
    const Contour l = {{0, 0}, {3, 0}, {3, 1}, {1, 1}, {1, 3}, {0, 3}};
    EXPECT_NEAR(triArea(triangulate({l})), 5.0f, 1e-4f);
}

TEST(TextMesh, RejectsEmptyAndDegenerateInput)
{
    EXPECT_FALSE(triangulate({}).ok());
    EXPECT_FALSE(triangulate({Contour{{0, 0}, {1, 1}}}).ok());                  // 2 points
    EXPECT_FALSE(triangulate({Contour{{0, 0}, {1, 0}, {2, 0}}}).ok());          // zero area
}

TEST(TextMesh, ExtrudeIsAClosedOutwardSolid)
{
    ExtrudeOptions eo;
    eo.depth = 0.5f;
    const MeshResult r = extrude({rect(0, 0, 4, 4), rect(1, 1, 3, 3, false)}, eo);
    ASSERT_TRUE(r.ok()) << r.error.toStdString();
    float volume = 0;
    EXPECT_TRUE(closedAndOriented(r.mesh, &volume));
    EXPECT_NEAR(volume, 12.0f * 0.5f, 1e-3f); // positive = normals point outward; value = area * depth
    for (const EditableVertex& v : r.mesh.vertices) {
        EXPECT_TRUE(v.hasNormal);
        EXPECT_NEAR(v.normal.length(), 1.0f, 1e-4f);
        EXPECT_LE(std::fabs(v.position.z), 0.2501f);
    }
}

TEST(TextMesh, ExtrudeCurvedLetterShapes)
{
    const MeshResult r = extrude({circle(0, 0, 5), circle(0, 0, 2, 16, false)}, ExtrudeOptions{});
    ASSERT_TRUE(r.ok());
    float volume = 0;
    EXPECT_TRUE(closedAndOriented(r.mesh, &volume));
    EXPECT_GT(volume, 0.0f);
    // smooth walls: no wall normal has a z component, and curved walls average neighbouring edges
    bool smoothWall = false;
    for (const EditableVertex& v : r.mesh.vertices)
        if (std::fabs(v.normal.z) < 1e-4f && std::fabs(v.normal.x) > 0.01f && std::fabs(v.normal.x) < 0.999f) smoothWall = true;
    EXPECT_TRUE(smoothWall);
}

TEST(TextMesh, CentreOptionMovesTheMeshToTheOrigin)
{
    ExtrudeOptions eo;
    eo.center = true;
    const MeshResult r = extrude({rect(10, 20, 14, 22)}, eo);
    ASSERT_TRUE(r.ok());
    Ogre::Vector3 lo(1e9f, 1e9f, 1e9f), hi(-1e9f, -1e9f, -1e9f);
    for (const EditableVertex& v : r.mesh.vertices) { lo.makeFloor(v.position); hi.makeCeil(v.position); }
    EXPECT_NEAR((lo.x + hi.x) * 0.5f, 0.0f, 1e-5f);
    EXPECT_NEAR((lo.y + hi.y) * 0.5f, 0.0f, 1e-5f);
}

TEST(TextMesh, ExtrudeRejectsBadDepth)
{
    ExtrudeOptions eo;
    eo.depth = 0.0f;
    EXPECT_FALSE(extrude({rect(0, 0, 1, 1)}, eo).ok());
    eo.depth = NAN;
    EXPECT_FALSE(extrude({rect(0, 0, 1, 1)}, eo).ok());
}

TEST(TextMesh, OutlinesFromTextArgumentGates)
{
    EXPECT_FALSE(outlinesFromText("", "", 1.0f).ok());
    EXPECT_FALSE(outlinesFromText("   ", "", 1.0f).ok());
    EXPECT_FALSE(outlinesFromText("A", "", 0.0f).ok());
    EXPECT_FALSE(outlinesFromText(QString(5000, 'a'), "", 1.0f).ok());
}


TEST(TextMesh, BevelledExtrudeStaysClosedAndLosesCornerVolume)
{
    ExtrudeOptions eo;
    eo.depth = 0.5f;
    eo.bevel = 0.1f;
    const MeshResult r = extrude({rect(0, 0, 4, 4), rect(1, 1, 3, 3, false)}, eo);
    ASSERT_TRUE(r.ok()) << r.error.toStdString();
    float volume = 0;
    EXPECT_TRUE(closedAndOriented(r.mesh, &volume));
    EXPECT_GT(volume, 0.0f);
    EXPECT_LT(volume, 12.0f * 0.5f);          // the chamfers remove material
    EXPECT_GT(volume, 12.0f * 0.5f * 0.85f);  // ...but only a little
    for (const EditableVertex& v : r.mesh.vertices) EXPECT_NEAR(v.normal.length(), 1.0f, 1e-3f);
}

TEST(TextMesh, BevelIsClampedBelowHalfTheDepth)
{
    ExtrudeOptions eo;
    eo.depth = 0.2f;
    eo.bevel = 5.0f;
    const MeshResult r = extrude({rect(0, 0, 4, 4)}, eo);
    ASSERT_TRUE(r.ok());
    float volume = 0;
    EXPECT_TRUE(closedAndOriented(r.mesh, &volume));
}

TEST(TextMesh, BendAlongPathMapsXToArcLengthAndKeepsUp)
{
    ExtrudeOptions eo;
    eo.depth = 0.2f;
    MeshResult r = extrude({rect(0, 0, 2, 1)}, eo);
    ASSERT_TRUE(r.ok());
    // quarter turn: path along +X for 2 units then along -Z
    std::vector<Ogre::Vector3> path = {{0, 0, 0}, {2, 0, 0}, {2, 0, -2}};
    QString err;
    ASSERT_TRUE(bendAlongPath(r.mesh, path, 0.0f, &err)) << err.toStdString();
    float maxY = -1e9f, minX = 1e9f;
    for (const EditableVertex& v : r.mesh.vertices) {
        maxY = std::max(maxY, v.position.y);
        minX = std::min(minX, v.position.x);
        EXPECT_NEAR(v.normal.length(), 1.0f, 1e-3f);
    }
    EXPECT_NEAR(maxY, 1.0f, 1e-4f); // up stays +Y on a ground-plane path
    EXPECT_NEAR(minX, 0.0f, 0.11f);
    // x == 2 is the corner: the end of the text lands at (2, y, 0) +- thickness
    float volume = 0;
    EXPECT_TRUE(closedAndOriented(r.mesh, &volume));
    EXPECT_GT(volume, 0.0f);
}

TEST(TextMesh, BendAlongPathRejectsADegeneratePath)
{
    MeshResult r = extrude({rect(0, 0, 2, 1)}, ExtrudeOptions{});
    QString err;
    EXPECT_FALSE(bendAlongPath(r.mesh, {{0, 0, 0}, {0, 0, 0}}, 0.0f, &err));
    EXPECT_FALSE(err.isEmpty());
}
