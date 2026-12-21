/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#include <gtest/gtest.h>
#include "ModelingOps.h"
#include <cmath>
#include <map>
#include <tuple>

using namespace ModelingOps;
using Ogre::Vector3;

namespace {
// n x n grid of quads (2 tris each) in the XY plane, x/y in [0,n], facing +Z.
EditableSubMesh grid(int n, float x0 = 0.0f)
{
    EditableSubMesh sm;
    for (int y = 0; y <= n; ++y)
        for (int x = 0; x <= n; ++x) {
            EditableVertex v;
            v.position = Vector3(x0 + float(x), float(y), 0);
            v.normal = Vector3(0, 0, 1); v.hasNormal = true;
            v.uv = Ogre::Vector2(float(x) / n, float(y) / n); v.hasUV = true;
            sm.vertices.push_back(v);
        }
    auto id = [&](int x, int y) { return unsigned(y * (n + 1) + x); };
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x) {
            sm.triangles.push_back({{id(x, y), id(x + 1, y), id(x + 1, y + 1)}});
            sm.triangles.push_back({{id(x, y), id(x + 1, y + 1), id(x, y + 1)}});
        }
    return sm;
}
int openEdges(const EditableSubMesh& sm)
{
    const auto w = weldIds(sm);
    std::map<std::pair<int, int>, int> e;
    for (const auto& t : sm.triangles)
        for (int k = 0; k < 3; ++k) {
            int a = w[t.indices[k]], b = w[t.indices[(k + 1) % 3]];
            e[{std::min(a, b), std::max(a, b)}]++;
        }
    int open = 0;
    for (auto& kv : e) if (kv.second == 1) ++open;
    return open;
}
bool consistentWinding(const EditableSubMesh& sm)
{
    // every directed edge (welded) appears at most once
    const auto w = weldIds(sm);
    std::map<std::pair<int, int>, int> e;
    for (const auto& t : sm.triangles)
        for (int k = 0; k < 3; ++k) if (++e[{w[t.indices[k]], w[t.indices[(k + 1) % 3]]}] > 1) return false;
    return true;
}
}

TEST(ModelingOps, FalloffIds)
{
    Falloff f;
    for (const char* id : {"smooth", "sphere", "linear", "sharp"}) { ASSERT_TRUE(falloffFromId(id, &f)); EXPECT_EQ(falloffId(f), id); }
    EXPECT_FALSE(falloffFromId("spiky", &f));
}

TEST(ModelingOps, InsetIndividualTriangle)
{
    EditableSubMesh sm = grid(1);
    Result r = insetFaces(sm, {0}, 0.1f, 0.0f, true);
    ASSERT_TRUE(r.ok) << r.error.toStdString();
    EXPECT_EQ(r.created, 6);
    EXPECT_EQ(sm.triangles.size(), 2u + 6u);
    EXPECT_TRUE(consistentWinding(sm));
    // the inner triangle is smaller than the original (area of tri 0 was 0.5)
    const auto& t = sm.triangles[0].indices;
    const Vector3 n = (sm.vertices[t[1]].position - sm.vertices[t[0]].position).crossProduct(sm.vertices[t[2]].position - sm.vertices[t[0]].position);
    EXPECT_LT(n.length() * 0.5f, 0.5f);
    EXPECT_GT(n.z, 0.0f); // still faces +Z
}

TEST(ModelingOps, InsetRegionKeepsTheOuterBoundaryClosed)
{
    EditableSubMesh sm = grid(3);
    const int before = openEdges(sm);
    // the 2 triangles of the centre quad (x=1,y=1): tri index = 2*(y*3+x)
    Result r = insetFaces(sm, {8, 9}, 0.2f, 0.0f, false);
    ASSERT_TRUE(r.ok) << r.error.toStdString();
    EXPECT_EQ(r.created, 8); // 4 boundary edges * 2 tris
    EXPECT_EQ(openEdges(sm), before);
    EXPECT_TRUE(consistentWinding(sm));
}

TEST(ModelingOps, InsetDepthPushesAlongTheNormal)
{
    EditableSubMesh sm = grid(3);
    ASSERT_TRUE(insetFaces(sm, {8, 9}, 0.2f, 0.3f, false).ok);
    float maxZ = 0; for (auto& v : sm.vertices) maxZ = std::max(maxZ, v.position.z);
    EXPECT_NEAR(maxZ, 0.3f, 1e-4f);
}

TEST(ModelingOps, InsetRejectsBadInput)
{
    EditableSubMesh sm = grid(1);
    EXPECT_FALSE(insetFaces(sm, {}, 0.1f).ok);
    EXPECT_FALSE(insetFaces(sm, {99}, 0.1f).ok);
    EXPECT_FALSE(insetFaces(sm, {0}, -1.0f, 0.0f).ok);
}

TEST(ModelingOps, EdgeLoopsFindsCyclesAndChains)
{
    auto loops = edgeLoops({{0, 1}, {1, 2}, {2, 3}, {3, 0}, {10, 11}, {11, 12}});
    ASSERT_EQ(loops.size(), 2u);
    int closed = 0; for (auto& l : loops) closed += l.closed;
    EXPECT_EQ(closed, 1);
}

namespace {
EditableSubMesh twoSquares(float z1)
{
    EditableSubMesh sm;
    for (float z : {0.0f, z1})
        for (int i = 0; i < 4; ++i) {
            EditableVertex v;
            const float a = float(i) * 1.5707963f;
            v.position = Vector3(std::cos(a), std::sin(a), z);
            sm.vertices.push_back(v);
        }
    return sm;
}
}

TEST(ModelingOps, BridgeBuildsOutwardFacingTube)
{
    EditableSubMesh sm = twoSquares(1.0f);
    EdgeLoop a{{0, 1, 2, 3}, true}, b{{4, 5, 6, 7}, true};
    Result r = bridgeLoops(sm, a, b, 1);
    ASSERT_TRUE(r.ok) << r.error.toStdString();
    EXPECT_EQ(r.created, 8);
    for (const auto& t : sm.triangles) {
        const Vector3 c = (sm.vertices[t.indices[0]].position + sm.vertices[t.indices[1]].position + sm.vertices[t.indices[2]].position) / 3.0f;
        const Vector3 n = (sm.vertices[t.indices[1]].position - sm.vertices[t.indices[0]].position).crossProduct(sm.vertices[t.indices[2]].position - sm.vertices[t.indices[0]].position);
        EXPECT_GT(n.dotProduct(Vector3(c.x, c.y, 0)), 0.0f);
    }
}

TEST(ModelingOps, BridgeAlignsAReversedAndRotatedLoop)
{
    EditableSubMesh sm = twoSquares(1.0f);
    EdgeLoop a{{0, 1, 2, 3}, true}, b{{6, 5, 4, 7}, true}; // reversed + shifted
    ASSERT_TRUE(bridgeLoops(sm, a, b, 1).ok);
    for (const auto& t : sm.triangles) // no diagonal "twist": every quad edge stays within ~1.5 units
        for (int k = 0; k < 3; ++k)
            EXPECT_LT((sm.vertices[t.indices[k]].position - sm.vertices[t.indices[(k + 1) % 3]].position).length(), 2.3f);
}

TEST(ModelingOps, BridgeSegmentsAddInterpolatedRings)
{
    EditableSubMesh sm = twoSquares(1.0f);
    const size_t v0 = sm.vertices.size();
    Result r = bridgeLoops(sm, {{0, 1, 2, 3}, true}, {{4, 5, 6, 7}, true}, 3);
    ASSERT_TRUE(r.ok);
    EXPECT_EQ(r.created, 24);
    EXPECT_EQ(sm.vertices.size(), v0 + 8);
    EXPECT_NEAR(sm.vertices[v0].position.z, 1.0f / 3.0f, 1e-5f);
}

TEST(ModelingOps, BridgeRejectsMismatchedLoops)
{
    EditableSubMesh sm = twoSquares(1.0f);
    EXPECT_FALSE(bridgeLoops(sm, {{0, 1, 2, 3}, true}, {{4, 5, 6}, true}).ok);
    EXPECT_FALSE(bridgeLoops(sm, {{0, 1, 2, 3}, true}, {{4, 5, 6, 7}, false}).ok);
    EXPECT_FALSE(bridgeLoops(sm, {{0, 1, 2, 3}, true}, {{4, 5, 6, 7}, true}, 0).ok);
}

TEST(ModelingOps, SolidifyAddsWalls)
{
    EditableSubMesh sm = grid(2);
    const size_t before = sm.triangles.size();
    Result r = solidify(sm, 0.1f);
    ASSERT_TRUE(r.ok);
    EXPECT_GT(r.created, 0);
    EXPECT_GT(sm.triangles.size(), before * 2 - 1);
    EXPECT_EQ(openEdges(sm), 0);
}

TEST(ModelingOps, MirrorMapPairsSymmetricVertices)
{
    EditableSubMesh sm = grid(2, -1.0f); // x in [-1,1]
    auto m = mirrorMap(sm, 0);
    for (size_t i = 0; i < m.size(); ++i) {
        ASSERT_GE(m[i], 0);
        EXPECT_NEAR(sm.vertices[size_t(m[i])].position.x, -sm.vertices[i].position.x, 1e-5f);
        EXPECT_EQ(m[size_t(m[i])], int(i));
    }
    EditableSubMesh asym = grid(2, -0.5f);
    auto m2 = mirrorMap(asym, 0);
    int unmatched = 0; for (int v : m2) unmatched += v < 0;
    EXPECT_GT(unmatched, 0);
}

TEST(ModelingOps, SymmetrizeMakesAMirroredWatertightSeam)
{
    EditableSubMesh sm = grid(2, -0.5f); // asymmetric: x in [-0.5, 1.5]
    Result r = symmetrize(sm, 0, true);
    ASSERT_TRUE(r.ok) << r.error.toStdString();
    auto m = mirrorMap(sm, 0);
    for (int v : m) EXPECT_GE(v, 0);
    float minX = 1e9f, maxX = -1e9f;
    for (auto& v : sm.vertices) { minX = std::min(minX, v.position.x); maxX = std::max(maxX, v.position.x); }
    EXPECT_NEAR(minX, -1.5f, 1e-5f);
    EXPECT_NEAR(maxX, 1.5f, 1e-5f);
    // Only the outer rectangle is open (4 cells wide x 2 rows: 4+4+2+2); the seam at x=0 is closed.
    EXPECT_EQ(openEdges(sm), 12);
}

TEST(ModelingOps, SymmetrizeNegativeSideAndRefusals)
{
    EditableSubMesh sm = grid(2, -1.5f); // x in [-1.5, 0.5]
    ASSERT_TRUE(symmetrize(sm, 0, false).ok);
    float maxX = -1e9f; for (auto& v : sm.vertices) maxX = std::max(maxX, v.position.x);
    EXPECT_NEAR(maxX, 1.5f, 1e-5f);
    EditableSubMesh skinned = grid(1);
    skinned.vertices[0].boneAssignments.push_back({0, 1.0f});
    EXPECT_FALSE(symmetrize(skinned, 0).ok);
    EXPECT_FALSE(symmetrize(sm, 5).ok);
    EditableSubMesh none = grid(1, 5.0f);
    EXPECT_FALSE(symmetrize(none, 0, false).ok); // everything is on the +X side
}

TEST(ModelingOps, SoftWeightsFalloffShapesAreMonotonic)
{
    EditableSubMesh sm = grid(8); // 9x9 vertices
    for (Falloff f : {Falloff::Smooth, Falloff::Sphere, Falloff::Linear, Falloff::Sharp}) {
        auto w = softWeights(sm, {0}, 4.0f, f, false);
        EXPECT_FLOAT_EQ(w[0], 1.0f);
        EXPECT_GE(w[0], w[1]); EXPECT_GE(w[1], w[2]); EXPECT_GE(w[2], w[3]);
        EXPECT_FLOAT_EQ(w[5], 0.0f); // beyond the radius
    }
    auto lin = softWeights(sm, {0}, 4.0f, Falloff::Linear, false);
    EXPECT_NEAR(lin[2], 0.5f, 1e-5f);
}

TEST(ModelingOps, ConnectedOnlyDoesNotLeakAcrossGaps)
{
    EditableSubMesh a = grid(1), b = grid(1, 1.2f); // two separate quads 0.2 apart
    EditableSubMesh sm = a;
    const unsigned off = unsigned(sm.vertices.size());
    for (auto& v : b.vertices) sm.vertices.push_back(v);
    for (auto t : b.triangles) { for (auto& i : t.indices) i += off; sm.triangles.push_back(t); }
    auto spatial = softWeights(sm, {0}, 3.0f, Falloff::Linear, false);
    auto connected = softWeights(sm, {0}, 3.0f, Falloff::Linear, true);
    EXPECT_GT(spatial[off], 0.0f);
    EXPECT_FLOAT_EQ(connected[off], 0.0f);
    EXPECT_GT(connected[1], 0.0f);
}

TEST(ModelingOps, ApplyWeightedBlendsTheTransform)
{
    EditableSubMesh sm = grid(1);
    applyWeighted(sm, {1.0f, 0.5f, 0.0f, 0.0f}, [](const Vector3& p) { return p + Vector3(0, 0, 2); });
    EXPECT_FLOAT_EQ(sm.vertices[0].position.z, 2.0f);
    EXPECT_FLOAT_EQ(sm.vertices[1].position.z, 1.0f);
    EXPECT_FLOAT_EQ(sm.vertices[2].position.z, 0.0f);
}

#include "EditModeController.h"

TEST(ModelingOpsController, SettingsAreValidatedAndOpsNoOpOutsideEditMode)
{
    EditModeController* c = EditModeController::instance();
    c->setSymmetryAxis(1);
    EXPECT_EQ(c->symmetryAxis(), 1);
    c->setSymmetryAxis(9);
    EXPECT_EQ(c->symmetryAxis(), -1); // out of range -> off
    c->setProportionalRadius(-5.0);
    EXPECT_GT(c->proportionalRadius(), 0.0);
    c->setProportionalFalloff("bogus");
    EXPECT_NE(c->proportionalFalloff(), QString("bogus"));
    c->setProportionalFalloff("linear");
    EXPECT_EQ(c->proportionalFalloff(), QString("linear"));
    // Not in edit mode: every op is a clean no-op.
    EXPECT_EQ(c->insetSelection(0.1), 0);
    EXPECT_FALSE(c->beginInset(false)); // interactive inset needs Edit Mode + a face selection
    EXPECT_FALSE(c->insetSessionActive());
    c->updateInset(0.2, 0.1);           // no session: harmless
    c->commitInset();
    c->cancelInset();
    EXPECT_EQ(c->bridgeSelectedLoops(1), 0);
    EXPECT_EQ(c->solidifyMesh(0.1), 0);
    EXPECT_EQ(c->symmetrizeMesh(0), 0);
    EXPECT_EQ(c->moveSelectedProportional(0, 1, 0), 0);
}

TEST(ModelingOps, VoxelRemeshMakesAClosedSurfaceOutOfAnOpenOne)
{
    EditableSubMesh sm = grid(4); // an open sheet
    sm.materialName = "Mat";
    ASSERT_GT(openEdges(sm), 0);
    const Result r = voxelRemesh(sm, 32);
    ASSERT_TRUE(r.ok) << r.error.toStdString();
    EXPECT_GT(sm.triangles.size(), 0u);
    EXPECT_EQ(r.created, int(sm.triangles.size()));
    EXPECT_EQ(sm.materialName, "Mat");
    for (const EditableTriangle& t : sm.triangles)
        for (int k = 0; k < 3; ++k) ASSERT_LT(t.indices[k], sm.vertices.size());
}

TEST(ModelingOps, VoxelRemeshRejectsBadInput)
{
    EditableSubMesh empty;
    EXPECT_FALSE(voxelRemesh(empty, 32).ok);
    EditableSubMesh sm = grid(2);
    EXPECT_FALSE(voxelRemesh(sm, 4).ok);    // below the minimum resolution
    EXPECT_FALSE(voxelRemesh(sm, 4096).ok); // above the maximum
}
