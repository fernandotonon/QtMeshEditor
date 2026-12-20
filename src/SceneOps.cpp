#include "SceneOps.h"

#include "Manager.h"
#include "PartOpsMesh.h"
#include "LightLinking.h"
#include "SelectionSet.h"

#include <OgreEntity.h>
#include <OgreSubEntity.h>
#include <OgreSceneNode.h>
#include <OgreSceneManager.h>
#include <OgreMatrix4.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <numeric>
#include <set>
#include <tuple>
#include <unordered_map>

namespace SceneOps {

namespace {

using Poly = std::vector<unsigned int>;

SetResult fail(const QString& msg)
{
    SetResult r;
    r.error = msg;
    return r;
}

bool validIndex(const SubMeshSet& s, int i)
{
    return i >= 0 && static_cast<size_t>(i) < s.subs.size();
}

// The polygons a submesh is made of: its n-gon faces when it has them,
// otherwise its triangles.
std::vector<Poly> polysOf(const EditableSubMesh& sub)
{
    std::vector<Poly> out;
    if (!sub.faces.empty()) {
        out.reserve(sub.faces.size());
        for (const auto& f : sub.faces) out.push_back(f.indices);
    } else {
        out.reserve(sub.triangles.size());
        for (const auto& t : sub.triangles)
            out.push_back({t.indices[0], t.indices[1], t.indices[2]});
    }
    return out;
}

// Build a submesh from a polygon subset of `src`, compacting the vertices.
EditableSubMesh buildFromPolys(const EditableSubMesh& src, const std::vector<Poly>& polys,
                               bool asFaces)
{
    EditableSubMesh out;
    out.materialName = src.materialName;
    out.usesSharedVertices = false;
    std::unordered_map<unsigned int, unsigned int> remap;
    auto mapVertex = [&](unsigned int v) {
        auto it = remap.find(v);
        if (it != remap.end()) return it->second;
        const unsigned int n = static_cast<unsigned int>(out.vertices.size());
        remap.emplace(v, n);
        out.vertices.push_back(src.vertices[v]);
        if (v < src.originalPositions.size())
            out.originalPositions.push_back(src.originalPositions[v]);
        else
            out.originalPositions.push_back(src.vertices[v].position);
        return n;
    };
    for (const Poly& p : polys) {
        Poly np;
        np.reserve(p.size());
        for (unsigned int v : p) np.push_back(mapVertex(v));
        if (asFaces) {
            EditableFace f;
            f.indices = np;
            out.faces.push_back(std::move(f));
        } else {
            EditableTriangle t;
            t.indices[0] = np[0]; t.indices[1] = np[1]; t.indices[2] = np[2];
            out.triangles.push_back(t);
        }
    }
    if (asFaces) triangulateFaces(out);
    // Carry UV-authoring marks (seams / pins) over to the compacted indices.
    for (uint64_t key : src.seamEdges) {
        auto a = remap.find(static_cast<unsigned int>(key >> 32));
        auto b = remap.find(static_cast<unsigned int>(key & 0xffffffffu));
        if (a != remap.end() && b != remap.end()) {
            const unsigned int lo = std::min(a->second, b->second);
            const unsigned int hi = std::max(a->second, b->second);
            out.seamEdges.insert((static_cast<uint64_t>(lo) << 32) | hi);
        }
    }
    for (unsigned int v : src.pinnedVertices) {
        auto it = remap.find(v);
        if (it != remap.end()) out.pinnedVertices.insert(it->second);
    }
    return out;
}

bool polysValid(const EditableSubMesh& sub, const std::vector<Poly>& polys)
{
    for (const Poly& p : polys) {
        if (p.size() < 3) return false;
        for (unsigned int v : p)
            if (v >= sub.vertices.size()) return false;
    }
    return true;
}

struct DisjointSet {
    std::vector<int> parent;
    explicit DisjointSet(size_t n) : parent(n) { std::iota(parent.begin(), parent.end(), 0); }
    int find(int x) { while (parent[x] != x) { parent[x] = parent[parent[x]]; x = parent[x]; } return x; }
    void unite(int a, int b) { a = find(a); b = find(b); if (a != b) parent[b] = a; }
};

} // namespace

size_t polygonCount(const EditableSubMesh& sub)
{
    return sub.faces.empty() ? sub.triangles.size() : sub.faces.size();
}

std::vector<uint32_t> polygonsForTriangles(const EditableSubMesh& sub,
                                           const std::vector<uint32_t>& localTriangles)
{
    if (sub.faces.empty()) return localTriangles;
    // Face k fans into (n - 2) consecutive triangles (triangulateFaces).
    std::vector<uint32_t> firstTri(sub.faces.size() + 1, 0);
    for (size_t k = 0; k < sub.faces.size(); ++k) {
        const size_t n = sub.faces[k].indices.size();
        firstTri[k + 1] = firstTri[k] + static_cast<uint32_t>(n >= 3 ? n - 2 : 0);
    }
    std::set<uint32_t> faces;
    for (uint32_t t : localTriangles) {
        auto it = std::upper_bound(firstTri.begin(), firstTri.end(), t);
        if (it == firstTri.begin() || it == firstTri.end()) continue;
        faces.insert(static_cast<uint32_t>(it - firstTri.begin() - 1));
    }
    return std::vector<uint32_t>(faces.begin(), faces.end());
}

SetResult joinSubMeshes(const SubMeshSet& in, const std::vector<int>& indices,
                        const std::string& material)
{
    std::set<int> uniq(indices.begin(), indices.end());
    if (uniq.size() < 2)
        return fail(QStringLiteral("join needs at least two distinct submeshes"));
    for (int i : uniq)
        if (!validIndex(in, i))
            return fail(QStringLiteral("submesh index %1 is out of range").arg(i));

    const int first = *uniq.begin();
    EditableSubMesh merged;
    merged.usesSharedVertices = false;
    merged.materialName = material.empty() ? in.subs[first].materialName : material;

    bool anyFaces = false;
    for (int i : uniq) anyFaces = anyFaces || !in.subs[i].faces.empty();

    for (int i : uniq) {
        const EditableSubMesh& s = in.subs[i];
        const unsigned int base = static_cast<unsigned int>(merged.vertices.size());
        merged.vertices.insert(merged.vertices.end(), s.vertices.begin(), s.vertices.end());
        for (size_t v = 0; v < s.vertices.size(); ++v)
            merged.originalPositions.push_back(v < s.originalPositions.size()
                                                   ? s.originalPositions[v] : s.vertices[v].position);
        for (uint64_t key : s.seamEdges) {
            const unsigned int a = static_cast<unsigned int>(key >> 32) + base;
            const unsigned int b = static_cast<unsigned int>(key & 0xffffffffu) + base;
            merged.seamEdges.insert((static_cast<uint64_t>(std::min(a, b)) << 32) | std::max(a, b));
        }
        for (unsigned int v : s.pinnedVertices) merged.pinnedVertices.insert(v + base);
        for (const Poly& p : polysOf(s)) {
            Poly np;
            for (unsigned int v : p) np.push_back(v + base);
            if (anyFaces) {
                EditableFace f; f.indices = std::move(np);
                merged.faces.push_back(std::move(f));
            } else {
                EditableTriangle t;
                t.indices[0] = np[0]; t.indices[1] = np[1]; t.indices[2] = np[2];
                merged.triangles.push_back(t);
            }
        }
    }
    if (anyFaces) triangulateFaces(merged);

    SetResult r;
    r.ok = true;
    r.changedIndex = first;
    for (size_t i = 0; i < in.subs.size(); ++i) {
        const int ii = static_cast<int>(i);
        if (ii == first) {
            r.set.subs.push_back(merged);
            r.set.names.push_back(in.names[i]);
            r.origin.emplace_back(uniq.begin(), uniq.end());
        } else if (!uniq.count(ii)) {
            r.set.subs.push_back(in.subs[i]);
            r.set.names.push_back(in.names[i]);
            r.origin.push_back({ii});
        }
    }
    return r;
}

SetResult splitSubMeshBySelection(const SubMeshSet& in, int index,
                                  const std::vector<uint32_t>& polygons)
{
    if (!validIndex(in, index))
        return fail(QStringLiteral("submesh index %1 is out of range").arg(index));
    const EditableSubMesh& src = in.subs[index];
    const std::vector<Poly> polys = polysOf(src);
    if (!polysValid(src, polys))
        return fail(QStringLiteral("submesh has invalid polygons"));

    std::vector<bool> take(polys.size(), false);
    size_t taken = 0;
    for (uint32_t p : polygons) {
        if (p >= polys.size())
            return fail(QStringLiteral("face index %1 is out of range").arg(p));
        if (!take[p]) { take[p] = true; ++taken; }
    }
    if (taken == 0)
        return fail(QStringLiteral("no faces selected"));
    if (taken == polys.size())
        return fail(QStringLiteral("the selection covers every face; nothing would remain"));

    std::vector<Poly> a, b;
    for (size_t i = 0; i < polys.size(); ++i) (take[i] ? b : a).push_back(polys[i]);
    const bool asFaces = !src.faces.empty();

    SetResult r;
    r.ok = true;
    r.changedIndex = index + 1;
    for (size_t i = 0; i < in.subs.size(); ++i) {
        if (static_cast<int>(i) == index) {
            r.set.subs.push_back(buildFromPolys(src, a, asFaces));
            r.set.names.push_back(in.names[i]);
            r.set.subs.push_back(buildFromPolys(src, b, asFaces));
            r.set.names.push_back(in.names[i].isEmpty() ? QStringLiteral("selection")
                                                        : in.names[i] + QStringLiteral(".selection"));
            r.origin.push_back({index});
            r.origin.push_back({index});
        } else {
            r.set.subs.push_back(in.subs[i]);
            r.set.names.push_back(in.names[i]);
            r.origin.push_back({static_cast<int>(i)});
        }
    }
    return r;
}

SetResult splitSubMeshByConnectedComponent(const SubMeshSet& in, int index)
{
    if (!validIndex(in, index))
        return fail(QStringLiteral("submesh index %1 is out of range").arg(index));
    const EditableSubMesh& src = in.subs[index];
    const std::vector<Poly> polys = polysOf(src);
    if (!polysValid(src, polys))
        return fail(QStringLiteral("submesh has invalid polygons"));
    if (polys.empty())
        return fail(QStringLiteral("submesh has no faces"));

    // Weld by quantised position so UV / hard-edge duplicates stay connected.
    using Key = std::tuple<long long, long long, long long>;
    std::map<Key, int> byPos;
    std::vector<int> rep(src.vertices.size());
    for (size_t v = 0; v < src.vertices.size(); ++v) {
        const auto& p = src.vertices[v].position;
        Key k{std::llround(p.x * 1e4), std::llround(p.y * 1e4), std::llround(p.z * 1e4)};
        auto it = byPos.emplace(k, static_cast<int>(v)).first;
        rep[v] = it->second;
    }
    DisjointSet ds(src.vertices.size());
    for (const Poly& p : polys)
        for (size_t k = 1; k < p.size(); ++k) ds.unite(rep[p[0]], rep[p[k]]);

    std::map<int, std::vector<Poly>> groups; // ordered by first-seen root below
    std::vector<int> order;
    for (const Poly& p : polys) {
        const int root = ds.find(rep[p[0]]);
        if (!groups.count(root)) order.push_back(root);
        groups[root].push_back(p);
    }
    if (order.size() < 2)
        return fail(QStringLiteral("the submesh is a single connected piece"));

    const bool asFaces = !src.faces.empty();
    SetResult r;
    r.ok = true;
    r.changedIndex = index;
    for (size_t i = 0; i < in.subs.size(); ++i) {
        if (static_cast<int>(i) != index) {
            r.set.subs.push_back(in.subs[i]);
            r.set.names.push_back(in.names[i]);
            r.origin.push_back({static_cast<int>(i)});
            continue;
        }
        for (size_t g = 0; g < order.size(); ++g) {
            r.set.subs.push_back(buildFromPolys(src, groups[order[g]], asFaces));
            const QString base = in.names[i].isEmpty() ? QStringLiteral("part") : in.names[i];
            r.set.names.push_back(g == 0 ? in.names[i]
                                         : QStringLiteral("%1.%2").arg(base).arg(g));
            r.origin.push_back({index});
        }
    }
    return r;
}

SetResult splitSubMeshByMaterial(const SubMeshSet& in, int index)
{
    if (!validIndex(in, index))
        return fail(QStringLiteral("submesh index %1 is out of range").arg(index));
    return fail(QStringLiteral("an Ogre submesh carries exactly one material, so there is "
                               "nothing to split by material"));
}

SetResult removeSubMesh(const SubMeshSet& in, int index)
{
    if (!validIndex(in, index))
        return fail(QStringLiteral("submesh index %1 is out of range").arg(index));
    if (in.subs.size() < 2)
        return fail(QStringLiteral("cannot remove the only submesh; delete the entity instead"));
    SetResult r;
    r.ok = true;
    r.changedIndex = -1;
    for (size_t i = 0; i < in.subs.size(); ++i) {
        if (static_cast<int>(i) == index) continue;
        r.set.subs.push_back(in.subs[i]);
        r.set.names.push_back(in.names[i]);
        r.origin.push_back({static_cast<int>(i)});
    }
    return r;
}

// ============================ Ogre adapter ================================

Ogre::Entity* findEntity(const std::string& entityName)
{
    Manager* mgr = Manager::getSingletonPtr();
    if (!mgr) return nullptr;
    for (Ogre::Entity* e : mgr->getEntities())
        if (e && e->getMovableType() == "Entity" && e->getName() == entityName)
            return e;
    return nullptr;
}

bool readSet(Ogre::Entity* entity, SubMeshSet& out)
{
    out = SubMeshSet();
    if (!PartOpsMesh::readSubMeshes(entity, out.subs)) return false;
    out.names.assign(out.subs.size(), QString());
    const auto& map = entity->getMesh()->getSubMeshNameMap();
    for (const auto& kv : map)
        if (kv.second < out.names.size() && !kv.first.empty())
            out.names[kv.second] = QString::fromStdString(kv.first);
    return true;
}

Ogre::MeshPtr buildMesh(const SubMeshSet& set, const std::string& baseName,
                        const QString& skeletonName)
{
    return PartOpsMesh::buildMesh(set.subs, baseName, skeletonName, set.names);
}

namespace {

QString skeletonOf(Ogre::Entity* e)
{
    if (e && e->getMesh() && e->getMesh()->hasSkeleton())
        return QString::fromStdString(e->getMesh()->getSkeletonName());
    return QString();
}

Plan planFromResult(Ogre::Entity* entity, const SetResult& r, const char* tag)
{
    Plan p;
    if (!r.ok) { p.error = r.error; return p; }
    Ogre::MeshPtr built = buildMesh(r.set, entity->getName() + "_" + tag, skeletonOf(entity));
    if (!built) { p.error = QStringLiteral("failed to build the edited mesh"); return p; }
    Swap sw{entity->getName(), entity->getMesh(), built, {}};
    for (const auto& o : r.origin) {
        std::vector<std::pair<int, int>> pairs;
        for (int old : o) pairs.emplace_back(0, old);
        sw.origin.push_back(std::move(pairs));
    }
    p.swaps.push_back(std::move(sw));
    p.newSubMeshIndex = r.changedIndex;
    p.ok = true;
    return p;
}

Plan planFail(const QString& msg)
{
    Plan p;
    p.error = msg;
    return p;
}

} // namespace

Plan planJoin(Ogre::Entity* entity, const std::vector<int>& indices, const std::string& material)
{
    SubMeshSet set;
    if (!entity || !readSet(entity, set)) return planFail(QStringLiteral("no readable mesh"));
    return planFromResult(entity, joinSubMeshes(set, indices, material), "joined");
}

Plan planSplitBySelection(Ogre::Entity* entity, int index, const std::vector<uint32_t>& polygons)
{
    SubMeshSet set;
    if (!entity || !readSet(entity, set)) return planFail(QStringLiteral("no readable mesh"));
    return planFromResult(entity, splitSubMeshBySelection(set, index, polygons), "split");
}

Plan planSplitByGlobalTriangles(Ogre::Entity* entity, const std::vector<uint32_t>& triangles)
{
    SubMeshSet set;
    if (!entity || !readSet(entity, set)) return planFail(QStringLiteral("no readable mesh"));
    if (triangles.empty()) return planFail(QStringLiteral("no faces selected"));
    std::vector<uint32_t> start(set.subs.size() + 1, 0);
    for (size_t i = 0; i < set.subs.size(); ++i)
        start[i + 1] = start[i] + static_cast<uint32_t>(set.subs[i].triangles.size());
    int target = -1;
    std::vector<uint32_t> local;
    for (uint32_t t : triangles) {
        auto it = std::upper_bound(start.begin(), start.end(), t);
        if (it == start.begin() || it == start.end())
            return planFail(QStringLiteral("face index %1 is out of range").arg(t));
        const int sub = static_cast<int>(it - start.begin() - 1);
        if (target >= 0 && sub != target)
            return planFail(QStringLiteral("the selected faces span more than one submesh"));
        target = sub;
        local.push_back(t - start[sub]);
    }
    return planFromResult(entity,
        splitSubMeshBySelection(set, target, polygonsForTriangles(set.subs[target], local)),
        "split");
}

Plan planSplitByComponent(Ogre::Entity* entity, int index)
{
    SubMeshSet set;
    if (!entity || !readSet(entity, set)) return planFail(QStringLiteral("no readable mesh"));
    return planFromResult(entity, splitSubMeshByConnectedComponent(set, index), "islands");
}

Plan planSplitByMaterial(Ogre::Entity* entity, int index)
{
    SubMeshSet set;
    if (!entity || !readSet(entity, set)) return planFail(QStringLiteral("no readable mesh"));
    return planFromResult(entity, splitSubMeshByMaterial(set, index), "bymat");
}

Plan planRemove(Ogre::Entity* entity, int index)
{
    SubMeshSet set;
    if (!entity || !readSet(entity, set)) return planFail(QStringLiteral("no readable mesh"));
    return planFromResult(entity, removeSubMesh(set, index), "removed");
}

Plan planMove(Ogre::Entity* src, int index, Ogre::Entity* dst)
{
    if (!src || !dst) return planFail(QStringLiteral("source or target entity not found"));
    if (src == dst) return planFail(QStringLiteral("source and target are the same mesh"));
    if (src->getMesh() == dst->getMesh())
        return planFail(QStringLiteral("source and target share one mesh"));
    SubMeshSet a, b;
    if (!readSet(src, a) || !readSet(dst, b))
        return planFail(QStringLiteral("no readable mesh"));
    if (index < 0 || static_cast<size_t>(index) >= a.subs.size())
        return planFail(QStringLiteral("submesh index %1 is out of range").arg(index));
    if (a.subs.size() < 2)
        return planFail(QStringLiteral("cannot move the only submesh of a mesh; "
                                       "move the whole entity instead"));

    EditableSubMesh moved = a.subs[index];
    bool weighted = false;
    for (const auto& v : moved.vertices) weighted = weighted || !v.boneAssignments.empty();
    const QString srcSkel = skeletonOf(src), dstSkel = skeletonOf(dst);
    if (weighted && srcSkel != dstSkel)
        return planFail(QStringLiteral("the submesh is skinned to skeleton '%1' but the target "
                                       "mesh uses '%2'; remove the skinning or pick a target "
                                       "with the same skeleton")
                            .arg(srcSkel, dstSkel.isEmpty() ? QStringLiteral("none") : dstSkel));
    if (!weighted) // static pieces stay unweighted on a skinned target
        for (auto& v : moved.vertices) v.boneAssignments.clear();

    QString name = a.names[index].isEmpty() ? QStringLiteral("moved") : a.names[index];
    b.subs.push_back(std::move(moved));
    b.names.push_back(name);
    a.subs.erase(a.subs.begin() + index);
    a.names.erase(a.names.begin() + index);

    Ogre::MeshPtr srcNew = buildMesh(a, src->getName() + "_moved_out", srcSkel);
    Ogre::MeshPtr dstNew = buildMesh(b, dst->getName() + "_moved_in", dstSkel);
    if (!srcNew || !dstNew) return planFail(QStringLiteral("failed to build the edited meshes"));

    Plan p;
    Swap srcSwap{src->getName(), src->getMesh(), srcNew, {}};
    for (int i = 0; i < static_cast<int>(a.subs.size()) + 1; ++i)
        if (i != index) srcSwap.origin.push_back({{0, i}});
    Swap dstSwap{dst->getName(), dst->getMesh(), dstNew, {}};
    for (int i = 0; i < static_cast<int>(b.subs.size()) - 1; ++i) dstSwap.origin.push_back({{1, i}});
    dstSwap.origin.push_back({{0, index}}); // the moved submesh keeps its visibility
    p.swaps.push_back(std::move(srcSwap));
    p.swaps.push_back(std::move(dstSwap));
    p.newSubMeshIndex = static_cast<int>(b.subs.size()) - 1;
    p.ok = true;
    return p;
}

Ogre::Entity* swapEntityMesh(const std::string& entityName, const Ogre::MeshPtr& mesh)
{
    Manager* mgr = Manager::getSingletonPtr();
    if (!mgr || !mesh) return nullptr;
    Ogre::Entity* cur = findEntity(entityName);
    if (!cur) return nullptr;
    Ogre::SceneNode* node = cur->getParentSceneNode();
    if (!node) return nullptr;

    // Drop every selection reference before freeing the entity (and its
    // sub-entities): same dangling-pointer rule as SplitMeshCommand.
    bool reselect = false;
    if (auto* sel = SelectionSet::getSingleton()) {
        reselect = sel->contains(node);
        sel->clearList();
    }
    node->detachObject(cur);
    mgr->getSceneMgr()->destroyEntity(cur);

    // Recreate under the SAME entity name (a node may carry several entities,
    // so Manager::createEntity's name-after-node rule does not apply).
    Ogre::Entity* ne = mgr->getSceneMgr()->createEntity(entityName, mesh);
    node->attachObject(ne);
    emit mgr->entityCreated(ne);
    LightLinking::onEntityCreated(ne);
    if (reselect)
        if (auto* sel = SelectionSet::getSingleton()) sel->selectOne(node);
    return ne;
}

namespace {
std::map<int, std::function<void()>>& visibilityListeners()
{
    static std::map<int, std::function<void()>> l;
    return l;
}
void notifyVisibility()
{
    const auto copy = visibilityListeners();
    for (const auto& kv : copy) kv.second();
}
} // namespace

int addVisibilityListener(std::function<void()> fn)
{
    static int next = 1;
    visibilityListeners()[next] = std::move(fn);
    return next++;
}

void removeVisibilityListener(int id) { visibilityListeners().erase(id); }

namespace {
std::vector<bool> visibilityOf(const std::string& entityName)
{
    std::vector<bool> v;
    if (Ogre::Entity* e = findEntity(entityName))
        for (unsigned i = 0; i < e->getNumSubEntities(); ++i)
            v.push_back(e->getSubEntity(i)->isVisible());
    return v;
}

void restoreVisibility(const std::string& entityName, const std::vector<bool>& v)
{
    if (Ogre::Entity* e = findEntity(entityName))
        for (unsigned i = 0; i < e->getNumSubEntities() && i < v.size(); ++i)
            e->getSubEntity(i)->setVisible(v[i]);
    notifyVisibility();
}

std::vector<std::string> materialsOf(const std::string& entityName)
{
    std::vector<std::string> v;
    if (Ogre::Entity* e = findEntity(entityName))
        for (unsigned i = 0; i < e->getNumSubEntities(); ++i)
            v.push_back(e->getSubEntity(i)->getMaterialName());
    return v;
}

// Re-bind live materials only where they differ from what the (re)built mesh
// already gives the sub-entity, so shared mesh defaults are never touched.
void restoreMaterials(const std::string& entityName, const std::vector<std::string>& v)
{
    if (Ogre::Entity* e = findEntity(entityName))
        for (unsigned i = 0; i < e->getNumSubEntities() && i < v.size(); ++i)
            if (!v[i].empty() && e->getSubEntity(i)->getMaterialName() != v[i])
                e->getSubEntity(i)->setMaterialName(v[i]);
}
} // namespace

bool applyPlan(const Plan& plan)
{
    if (!plan.ok) return false;
    // Validate every target before touching any, so a missing second mesh can
    // never leave the first one already edited.
    for (const Swap& s : plan.swaps) {
        Ogre::Entity* e = findEntity(s.entityName);
        if (!e || !e->getParentSceneNode()) return false;
    }
    plan.visBefore.clear();
    plan.matBefore.clear();
    for (const Swap& s : plan.swaps) {
        plan.visBefore.push_back(visibilityOf(s.entityName));
        plan.matBefore.push_back(materialsOf(s.entityName));
    }
    for (size_t i = 0; i < plan.swaps.size(); ++i) {
        if (swapEntityMesh(plan.swaps[i].entityName, plan.swaps[i].after)) continue;
        // Roll back only the swaps that completed.
        for (size_t j = i; j-- > 0;) {
            swapEntityMesh(plan.swaps[j].entityName, plan.swaps[j].before);
            restoreVisibility(plan.swaps[j].entityName, plan.visBefore[j]);
            restoreMaterials(plan.swaps[j].entityName, plan.matBefore[j]);
        }
        return false;
    }
    // Carry hidden submeshes (and per-entity materials) across the rebuild: a
    // new submesh is visible when any submesh it descends from was (or when
    // its origin is unknown); a single-source piece keeps its live material.
    for (const Swap& s : plan.swaps) {
        Ogre::Entity* e = findEntity(s.entityName);
        if (!e) continue;
        for (unsigned k = 0; k < e->getNumSubEntities() && k < s.origin.size(); ++k) {
            bool visible = s.origin[k].empty();
            for (const auto& [swapIdx, old] : s.origin[k]) {
                const auto& vb = plan.visBefore[static_cast<size_t>(swapIdx)];
                if (old < 0 || static_cast<size_t>(old) >= vb.size() || vb[old]) visible = true;
            }
            e->getSubEntity(k)->setVisible(visible);
            if (s.origin[k].size() == 1) {
                const auto& [swapIdx, old] = s.origin[k].front();
                const auto& mb = plan.matBefore[static_cast<size_t>(swapIdx)];
                if (old >= 0 && static_cast<size_t>(old) < mb.size() && !mb[old].empty() &&
                    e->getSubEntity(k)->getMaterialName() != mb[old])
                    e->getSubEntity(k)->setMaterialName(mb[old]);
            }
        }
    }
    notifyVisibility();
    return true;
}

bool revertPlan(const Plan& plan)
{
    bool ok = true;
    for (auto it = plan.swaps.rbegin(); it != plan.swaps.rend(); ++it)
        ok = swapEntityMesh(it->entityName, it->before) && ok;
    for (size_t i = 0; i < plan.swaps.size() && i < plan.visBefore.size(); ++i)
        restoreVisibility(plan.swaps[i].entityName, plan.visBefore[i]);
    for (size_t i = 0; i < plan.swaps.size() && i < plan.matBefore.size(); ++i)
        restoreMaterials(plan.swaps[i].entityName, plan.matBefore[i]);
    return ok;
}

bool setSubEntityVisible(const std::string& entityName, int index, bool visible)
{
    Ogre::Entity* e = findEntity(entityName);
    if (!e || index < 0 || static_cast<unsigned>(index) >= e->getNumSubEntities()) return false;
    e->getSubEntity(static_cast<unsigned>(index))->setVisible(visible);
    notifyVisibility();
    return true;
}

bool isSubEntityVisible(const std::string& entityName, int index)
{
    Ogre::Entity* e = findEntity(entityName);
    if (!e || index < 0 || static_cast<unsigned>(index) >= e->getNumSubEntities()) return false;
    return e->getSubEntity(static_cast<unsigned>(index))->isVisible();
}

Plan planMoveEntity(Ogre::Entity* entity, Ogre::SceneNode* target, bool keepWorld)
{
    if (!entity || !target) return planFail(QStringLiteral("entity or target node not found"));
    Ogre::SceneNode* from = entity->getParentSceneNode();
    if (!from) return planFail(QStringLiteral("entity is not attached to a node"));
    if (from == target) return planFail(QStringLiteral("entity is already on that node"));

    Plan p;
    p.ok = true;
    if (!keepWorld) return p; // plain re-attach, no mesh change.

    if (entity->getMesh()->hasSkeleton())
        return planFail(QStringLiteral("keep-world cannot be applied to a skinned mesh (its "
                                       "placement comes from the skeleton); use keep-local"));

    from->_update(true, true);
    target->_update(true, true);
    const Ogre::Affine3 m = target->_getFullTransform().inverse() * from->_getFullTransform();
    const Ogre::Matrix3 lin = m.linear();
    bool isIdentity = m.getTrans().squaredLength() < 1e-10f;
    for (int r = 0; r < 3 && isIdentity; ++r)
        for (int c = 0; c < 3; ++c)
            if (std::abs(lin[r][c] - (r == c ? 1.0f : 0.0f)) > 1e-5f) { isIdentity = false; break; }
    if (isIdentity) return p;

    SubMeshSet set;
    if (!readSet(entity, set)) return planFail(QStringLiteral("no readable mesh"));
    const Ogre::Matrix3 nrm = lin.Inverse().Transpose();
    for (auto& s : set.subs)
        for (auto& v : s.vertices) {
            v.position = m * v.position;
            if (v.hasNormal) { v.normal = nrm * v.normal; v.normal.normalise(); }
            if (v.hasTangent) {
                Ogre::Vector3 t = lin * Ogre::Vector3(v.tangent.x, v.tangent.y, v.tangent.z);
                t.normalise();
                v.tangent = Ogre::Vector4(t.x, t.y, t.z, v.tangent.w);
            }
        }
    Ogre::MeshPtr built = buildMesh(set, entity->getName() + "_rebased", QString());
    if (!built) return planFail(QStringLiteral("failed to build the re-based mesh"));
    Swap sw{entity->getName(), entity->getMesh(), built, {}};
    for (int i = 0; i < static_cast<int>(set.subs.size()); ++i) sw.origin.push_back({{0, i}});
    p.swaps.push_back(std::move(sw));
    return p;
}

bool attachEntityToNode(const std::string& entityName, const std::string& nodeName)
{
    Manager* mgr = Manager::getSingletonPtr();
    if (!mgr || !mgr->getSceneMgr()->hasSceneNode(nodeName)) return false;
    Ogre::Entity* e = findEntity(entityName);
    if (!e) return false;
    Ogre::SceneNode* target = mgr->getSceneMgr()->getSceneNode(nodeName);
    Ogre::SceneNode* from = e->getParentSceneNode();
    if (from == target) return true;

    if (auto* sel = SelectionSet::getSingleton()) sel->clearList();
    if (from) from->detachObject(e);
    target->attachObject(e);
    emit mgr->entityCreated(e); // makes the Scene tree rebuild.
    if (auto* sel = SelectionSet::getSingleton()) sel->selectOne(target);
    return true;
}

} // namespace SceneOps
