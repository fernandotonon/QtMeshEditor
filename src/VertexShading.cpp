/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#include "VertexShading.h"

#include <OgreMesh.h>

#include <QByteArray>

#include <algorithm>
#include <unordered_map>

namespace VertexShading {

namespace {

constexpr const char* kShadingKeyPrefix = "qtme.shading.";
constexpr const char* kSplitKeyPrefix = "qtme.splitsrc.";

std::string shadingKey(size_t i) { return std::string(kShadingKeyPrefix) + std::to_string(i); }
std::string splitKey(size_t i) { return std::string(kSplitKeyPrefix) + std::to_string(i); }

uint64_t edgeKey(unsigned int a, unsigned int b)
{
    if (a > b) std::swap(a, b);
    return (static_cast<uint64_t>(a) << 32) | b;
}

bool sameVertex(const EditableVertex& a, const EditableVertex& b)
{
    if (a.hasNormal != b.hasNormal || a.hasUV != b.hasUV || a.hasColor != b.hasColor
        || a.hasTangent != b.hasTangent)
        return false;
    if (a.position != b.position || a.normal != b.normal || a.uv != b.uv || a.color != b.color
        || a.tangent != b.tangent)
        return false;
    if (a.boneAssignments.size() != b.boneAssignments.size()) return false;
    for (size_t i = 0; i < a.boneAssignments.size(); ++i)
        if (a.boneAssignments[i].boneIndex != b.boneAssignments[i].boneIndex
            || a.boneAssignments[i].weight != b.boneAssignments[i].weight)
            return false;
    return true;
}

unsigned int* cornerSlot(EditableSubMesh& sub, size_t f, size_t ci)
{
    if (!sub.faces.empty()) return &sub.faces[f].indices[ci];
    return &sub.triangles[f].indices[ci];
}

/// Working state for one split / merge pass: reference counts per vertex (per
/// corner occurrence) and per flat-like face, plus the duplicate -> root map.
struct Pass {
    EditableSubMesh& sub;
    std::vector<int> refs;
    std::vector<int> flatRefs;
    std::unordered_map<unsigned int, unsigned int> originOf;

    explicit Pass(EditableSubMesh& s) : sub(s)
    {
        refs.assign(sub.vertices.size(), 0);
        flatRefs.assign(sub.vertices.size(), 0);
        const size_t n = faceCount(sub);
        for (size_t f = 0; f < n; ++f) {
            const bool flat = isFlatLike(modeOf(sub, f));
            for (unsigned int v : faceCorners(sub, f)) {
                if (v >= refs.size()) continue;
                ++refs[v];
                if (flat) ++flatRefs[v];
            }
        }
        for (const auto& p : sub.splitOrigin) originOf[p.first] = p.second;
    }

    void rebind(size_t f, size_t ci, unsigned int to)
    {
        unsigned int* slot = cornerSlot(sub, f, ci);
        const unsigned int from = *slot;
        const bool flat = isFlatLike(modeOf(sub, f));
        if (from < refs.size()) { --refs[from]; if (flat) --flatRefs[from]; }
        *slot = to;
        ++refs[to];
        if (flat) ++flatRefs[to];
    }

    /// Duplicate corner `ci` of `f` when anyone else uses the vertex.
    bool splitCorner(size_t f, size_t ci)
    {
        const unsigned int v = *cornerSlot(sub, f, ci);
        if (v >= refs.size() || refs[v] <= 1) return false;
        const unsigned int nv = static_cast<unsigned int>(sub.vertices.size());
        sub.vertices.push_back(sub.vertices[v]);
        if (sub.originalPositions.size() == nv) sub.originalPositions.push_back(sub.originalPositions[v]);
        refs.push_back(0);
        flatRefs.push_back(0);
        const auto it = originOf.find(v);
        const unsigned int root = (it != originOf.end()) ? it->second : v;
        originOf[nv] = root;
        sub.splitOrigin.emplace_back(nv, root);
        rebind(f, ci, nv);
        return true;
    }

    bool mergeCorner(size_t f, size_t ci)
    {
        const unsigned int v = *cornerSlot(sub, f, ci);
        const auto it = originOf.find(v);
        if (it == originOf.end() || v >= refs.size()) return false;
        const unsigned int src = it->second;
        if (src >= sub.vertices.size() || src == v || refs[v] != 1 || flatRefs[src] > 0) return false;
        if (!sameVertex(sub.vertices[v], sub.vertices[src])) return false;
        rebind(f, ci, src);
        return true;
    }
};

/// Remove vertices flagged in `remove`, remapping every index-bearing array.
void compact(EditableSubMesh& sub, const std::vector<char>& remove)
{
    std::vector<unsigned int> remap(sub.vertices.size(), 0);
    unsigned int next = 0;
    for (size_t i = 0; i < sub.vertices.size(); ++i)
        remap[i] = remove[i] ? ~0u : next++;

    const bool origOk = sub.originalPositions.size() == sub.vertices.size();
    std::vector<EditableVertex> kept;
    std::vector<Ogre::Vector3> keptOrig;
    kept.reserve(next);
    for (size_t i = 0; i < sub.vertices.size(); ++i) {
        if (remove[i]) continue;
        kept.push_back(std::move(sub.vertices[i]));
        if (origOk) keptOrig.push_back(sub.originalPositions[i]);
    }
    sub.vertices = std::move(kept);
    if (origOk) sub.originalPositions = std::move(keptOrig);

    for (auto& face : sub.faces)
        for (auto& v : face.indices) v = remap[v];
    for (auto& tri : sub.triangles)
        for (auto& v : tri.indices) v = remap[v];

    std::unordered_set<uint64_t> seams;
    for (uint64_t key : sub.seamEdges) {
        const auto a = static_cast<unsigned int>(key >> 32);
        const auto b = static_cast<unsigned int>(key & 0xffffffffu);
        if (a < remap.size() && b < remap.size() && remap[a] != ~0u && remap[b] != ~0u)
            seams.insert(edgeKey(remap[a], remap[b]));
    }
    sub.seamEdges = std::move(seams);

    std::unordered_set<unsigned int> pins;
    for (unsigned int p : sub.pinnedVertices)
        if (p < remap.size() && remap[p] != ~0u) pins.insert(remap[p]);
    sub.pinnedVertices = std::move(pins);

    std::vector<std::pair<unsigned int, unsigned int>> origin;
    for (const auto& p : sub.splitOrigin)
        if (p.first < remap.size() && p.second < remap.size() && remap[p.first] != ~0u
            && remap[p.second] != ~0u)
            origin.emplace_back(remap[p.first], remap[p.second]);
    sub.splitOrigin = std::move(origin);
}

int dropOrphans(Pass& pass)
{
    std::vector<char> remove(pass.sub.vertices.size(), 0);
    int n = 0;
    for (const auto& p : pass.sub.splitOrigin) {
        if (p.first < remove.size() && pass.refs[p.first] == 0 && !remove[p.first]) {
            remove[p.first] = 1;
            ++n;
        }
    }
    if (n) compact(pass.sub, remove);
    return n;
}

void resyncTriangles(EditableSubMesh& sub)
{
    if (!sub.faces.empty()) triangulateFaces(sub);
}

} // namespace

size_t faceCount(const EditableSubMesh& sub)
{
    return sub.faces.empty() ? sub.triangles.size() : sub.faces.size();
}

std::vector<unsigned int> faceCorners(const EditableSubMesh& sub, size_t f)
{
    if (!sub.faces.empty()) {
        if (f >= sub.faces.size()) return {};
        return sub.faces[f].indices;
    }
    if (f >= sub.triangles.size()) return {};
    return {sub.triangles[f].indices[0], sub.triangles[f].indices[1], sub.triangles[f].indices[2]};
}

FaceShadingMode modeOf(const EditableSubMesh& sub, size_t f)
{
    if (f >= sub.faceShading.size()) return FaceShadingMode::Smooth;
    const uint8_t v = sub.faceShading[f];
    return v <= 3 ? static_cast<FaceShadingMode>(v) : FaceShadingMode::Smooth;
}

bool isFlatLike(FaceShadingMode m)
{
    return m == FaceShadingMode::Flat || m == FaceShadingMode::Textured;
}

const char* modeId(FaceShadingMode m)
{
    switch (m) {
    case FaceShadingMode::Flat: return "flat";
    case FaceShadingMode::Textured: return "textured";
    case FaceShadingMode::TexturedSmooth: return "textured-smooth";
    case FaceShadingMode::Smooth: break;
    }
    return "smooth";
}

bool modeFromId(const std::string& idIn, FaceShadingMode* out)
{
    std::string id;
    for (char c : idIn) id += (c == '_') ? '-' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    FaceShadingMode m;
    if (id == "smooth" || id == "g" || id == "gouraud") m = FaceShadingMode::Smooth;
    else if (id == "flat" || id == "f" || id == "c") m = FaceShadingMode::Flat;
    else if (id == "textured" || id == "d") m = FaceShadingMode::Textured;
    else if (id == "textured-smooth" || id == "h") m = FaceShadingMode::TexturedSmooth;
    else return false;
    if (out) *out = m;
    return true;
}

void normalizeSize(EditableSubMesh& sub)
{
    if (sub.faceShading.empty()) return;
    sub.faceShading.resize(faceCount(sub), 0);
}

SetResult setModes(EditableSubMesh& sub, const std::vector<size_t>& faces, FaceShadingMode mode)
{
    SetResult r;
    const size_t n = faceCount(sub);
    for (size_t f : faces) {
        if (f >= n) {
            r.ok = false;
            r.error = "face index " + std::to_string(f) + " out of range (" + std::to_string(n) + " faces)";
            return r;
        }
    }
    bool anyChange = false;
    for (size_t f : faces)
        if (modeOf(sub, f) != mode) { anyChange = true; break; }
    if (!anyChange) return r;

    if (sub.faceShading.size() != n) sub.faceShading.resize(n, 0);
    Pass pass(sub);
    const bool toFlat = isFlatLike(mode);
    std::vector<size_t> released;
    for (size_t f : faces) {
        const FaceShadingMode old = modeOf(sub, f);
        if (old == mode) continue;
        r.changed = true;
        const bool wasFlat = isFlatLike(old);
        if (toFlat && !wasFlat) {
            // Split FIRST (while the face still counts as smooth), then mark it
            // and move its corners into the flat reference counts.
            const size_t cn = faceCorners(sub, f).size();
            for (size_t ci = 0; ci < cn; ++ci)
                if (pass.splitCorner(f, ci)) ++r.verticesSplit;
            sub.faceShading[f] = static_cast<uint8_t>(mode);
            for (unsigned int v : faceCorners(sub, f)) ++pass.flatRefs[v];
        } else if (!toFlat && wasFlat) {
            // Release the face now; the merges happen in a second phase so that a bulk
            // flat -> smooth sees ALL the released sources (otherwise an early face is
            // blocked by a later one that is about to leave flat too).
            for (unsigned int v : faceCorners(sub, f)) --pass.flatRefs[v];
            sub.faceShading[f] = static_cast<uint8_t>(mode);
            released.push_back(f);
        } else {
            sub.faceShading[f] = static_cast<uint8_t>(mode);
        }
    }
    for (size_t f : released) {
        const size_t cn = faceCorners(sub, f).size();
        for (size_t ci = 0; ci < cn; ++ci)
            if (pass.mergeCorner(f, ci)) ++r.verticesMerged;
    }
    dropOrphans(pass);
    resyncTriangles(sub);
    return r;
}

SetResult setMode(EditableSubMesh& sub, size_t f, FaceShadingMode mode)
{
    return setModes(sub, {f}, mode);
}

int isolateFaces(EditableSubMesh& sub, const std::vector<size_t>& faces)
{
    Pass pass(sub);
    int created = 0;
    const size_t n = faceCount(sub);
    for (size_t f : faces) {
        if (f >= n) continue;
        const size_t cn = faceCorners(sub, f).size();
        for (size_t ci = 0; ci < cn; ++ci)
            if (pass.splitCorner(f, ci)) ++created;
    }
    if (created) resyncTriangles(sub);
    return created;
}

int separateFromRest(EditableSubMesh& sub, const std::vector<size_t>& group)
{
    Pass pass(sub);
    const size_t n = faceCount(sub);
    std::vector<int> inGroup(sub.vertices.size(), 0);
    for (size_t f : group) {
        if (f >= n) continue;
        for (unsigned int v : faceCorners(sub, f))
            if (v < inGroup.size()) ++inGroup[v];
    }
    std::vector<char> outsideUses(inGroup.size(), 0); // decided BEFORE any rebinding changes refs
    for (size_t v = 0; v < inGroup.size(); ++v) outsideUses[v] = pass.refs[v] > inGroup[v];
    std::unordered_map<unsigned int, unsigned int> dupOf;
    int created = 0;
    for (size_t f : group) {
        if (f >= n) continue;
        const size_t cn = faceCorners(sub, f).size();
        for (size_t ci = 0; ci < cn; ++ci) {
            const unsigned int v = *cornerSlot(sub, f, ci);
            if (v >= inGroup.size() || !outsideUses[v]) continue; // nobody outside uses it
            auto it = dupOf.find(v);
            if (it == dupOf.end()) {
                const unsigned int nv = static_cast<unsigned int>(sub.vertices.size());
                sub.vertices.push_back(sub.vertices[v]);
                if (sub.originalPositions.size() == nv) sub.originalPositions.push_back(sub.originalPositions[v]);
                pass.refs.push_back(0);
                pass.flatRefs.push_back(0);
                const auto o = pass.originOf.find(v);
                const unsigned int root = (o != pass.originOf.end()) ? o->second : v;
                pass.originOf[nv] = root;
                sub.splitOrigin.emplace_back(nv, root);
                it = dupOf.emplace(v, nv).first;
                ++created;
            }
            pass.rebind(f, ci, it->second);
        }
    }
    if (created) resyncTriangles(sub);
    return created;
}

int isolateFace(EditableSubMesh& sub, size_t f)
{
    return isolateFaces(sub, {f});
}

Ogre::ColourValue faceColour(const EditableSubMesh& sub, size_t f)
{
    const auto corners = faceCorners(sub, f);
    if (corners.empty()) return Ogre::ColourValue::White;
    float r = 0, g = 0, b = 0, a = 0;
    int n = 0;
    for (unsigned int v : corners) {
        if (v >= sub.vertices.size()) continue;
        const auto& vert = sub.vertices[v];
        const Ogre::ColourValue c = vert.hasColor ? vert.color : Ogre::ColourValue::White;
        r += c.r; g += c.g; b += c.b; a += c.a;
        ++n;
    }
    if (!n) return Ogre::ColourValue::White;
    const float inv = 1.0f / static_cast<float>(n);
    return Ogre::ColourValue(r * inv, g * inv, b * inv, a * inv);
}

void setFaceColour(EditableSubMesh& sub, size_t f, const Ogre::ColourValue& c, bool isolate)
{
    if (f >= faceCount(sub)) return;
    if (isolate) isolateFace(sub, f);
    for (unsigned int v : faceCorners(sub, f)) {
        if (v >= sub.vertices.size()) continue;
        sub.vertices[v].hasColor = true;
        sub.vertices[v].color = c;
    }
}

void flattenFace(EditableSubMesh& sub, size_t f)
{
    if (f >= faceCount(sub)) return;
    const Ogre::ColourValue mean = faceColour(sub, f);
    setFaceColour(sub, f, mean, true);
}

Summary summarize(const EditableSubMesh& sub)
{
    Summary s;
    const size_t n = faceCount(sub);
    s.total = static_cast<int>(n);
    for (size_t f = 0; f < n; ++f) {
        switch (modeOf(sub, f)) {
        case FaceShadingMode::Smooth: ++s.smooth; break;
        case FaceShadingMode::Flat: ++s.flat; break;
        case FaceShadingMode::Textured: ++s.textured; break;
        case FaceShadingMode::TexturedSmooth: ++s.texturedSmooth; break;
        }
    }
    return s;
}

Summary summarize(const std::vector<EditableSubMesh>& subs)
{
    Summary s;
    for (const auto& sub : subs) {
        const Summary one = summarize(sub);
        s.smooth += one.smooth;
        s.flat += one.flat;
        s.textured += one.textured;
        s.texturedSmooth += one.texturedSmooth;
        s.total += one.total;
    }
    return s;
}

int removeOrphanDuplicates(EditableSubMesh& sub)
{
    Pass pass(sub);
    return dropOrphans(pass);
}

QString encodeModes(const std::vector<uint8_t>& modes)
{
    QByteArray out;
    size_t i = 0;
    while (i < modes.size()) {
        const uint8_t v = modes[i];
        size_t run = 1;
        while (i + run < modes.size() && modes[i + run] == v && run < 255) ++run;
        out.append(static_cast<char>(v));
        out.append(static_cast<char>(static_cast<uint8_t>(run)));
        i += run;
    }
    return QString::fromLatin1(out.toBase64());
}

bool decodeModes(const QString& text, std::vector<uint8_t>* out)
{
    if (!out) return false;
    out->clear();
    const QByteArray raw = QByteArray::fromBase64(text.toLatin1());
    if (raw.size() % 2 != 0) return false;
    for (int i = 0; i + 1 < raw.size(); i += 2) {
        const uint8_t v = static_cast<uint8_t>(raw[i]);
        const uint8_t run = static_cast<uint8_t>(raw[i + 1]);
        if (v > 3 || run == 0) { out->clear(); return false; }
        out->insert(out->end(), run, v);
    }
    return true;
}

void writeBindings(Ogre::Mesh* mesh, const std::vector<EditableSubMesh>& subs)
{
    if (!mesh) return;
    auto& bindings = mesh->getUserObjectBindings();
    for (size_t i = 0; i < subs.size(); ++i) {
        const auto& sub = subs[i];
        if (sub.faceShading.empty()) {
            bindings.eraseUserAny(shadingKey(i));
            bindings.eraseUserAny(splitKey(i));
            continue;
        }
        std::vector<uint8_t> modes = sub.faceShading;
        const size_t n = faceCount(sub);
        if (modes.size() > n) modes.clear();      // faces were deleted: alignment is lost
        else modes.resize(n, 0);                  // faces were appended: they are Smooth
        if (modes.empty()) {
            bindings.eraseUserAny(shadingKey(i));
            bindings.eraseUserAny(splitKey(i));
            continue;
        }
        bindings.setUserAny(shadingKey(i), Ogre::Any(encodeModes(modes).toStdString()));
        if (sub.splitOrigin.empty()) {
            bindings.eraseUserAny(splitKey(i));
        } else {
            std::vector<uint32_t> flat;
            flat.reserve(sub.splitOrigin.size() * 2);
            for (const auto& p : sub.splitOrigin) { flat.push_back(p.first); flat.push_back(p.second); }
            bindings.setUserAny(splitKey(i), Ogre::Any(flat));
        }
    }
}

bool readModesFromMesh(const Ogre::Mesh* mesh, size_t subMeshIndex, std::vector<uint8_t>* out)
{
    if (!mesh || !out) return false;
    const auto any = mesh->getUserObjectBindings().getUserAny(shadingKey(subMeshIndex));
    if (!any.has_value()) return false;
    try {
        return decodeModes(QString::fromStdString(Ogre::any_cast<std::string>(any)), out) && !out->empty();
    } catch (...) {
        return false;
    }
}

bool modeFromMatType(char typeChar, FaceShadingMode* out)
{
    FaceShadingMode m;
    switch (typeChar) {
    case 'C': m = FaceShadingMode::Flat; break;
    case 'G': m = FaceShadingMode::Smooth; break;
    case 'D': m = FaceShadingMode::Textured; break;
    case 'T': m = FaceShadingMode::Textured; break;
    case 'H': m = FaceShadingMode::TexturedSmooth; break;
    default: return false;
    }
    if (out) *out = m;
    return true;
}

char matTypeFor(FaceShadingMode mode, bool textured)
{
    switch (mode) {
    case FaceShadingMode::Flat: return textured ? 'D' : 'C';
    case FaceShadingMode::Textured: return textured ? 'D' : 'C';
    case FaceShadingMode::TexturedSmooth: return textured ? 'H' : 'G';
    case FaceShadingMode::Smooth: break;
    }
    return textured ? 'H' : 'G';
}

void readBindings(const Ogre::Mesh* mesh, std::vector<EditableSubMesh>& subs)
{
    if (!mesh) return;
    for (size_t i = 0; i < subs.size(); ++i) {
        auto& sub = subs[i];
        sub.faceShading.clear();
        sub.splitOrigin.clear();
        const auto any = mesh->getUserObjectBindings().getUserAny(shadingKey(i));
        if (!any.has_value()) continue;
        std::vector<uint8_t> modes;
        try {
            if (!decodeModes(QString::fromStdString(Ogre::any_cast<std::string>(any)), &modes)) continue;
        } catch (...) {
            continue;
        }
        if (modes.size() != faceCount(sub)) continue; // stale: topology changed since it was written
        sub.faceShading = std::move(modes);

        const auto srcAny = mesh->getUserObjectBindings().getUserAny(splitKey(i));
        if (!srcAny.has_value()) continue;
        try {
            const auto flat = Ogre::any_cast<std::vector<uint32_t>>(srcAny);
            const auto vc = static_cast<uint32_t>(sub.vertices.size());
            for (size_t k = 0; k + 1 < flat.size(); k += 2)
                if (flat[k] < vc && flat[k + 1] < vc && flat[k] != flat[k + 1])
                    sub.splitOrigin.emplace_back(flat[k], flat[k + 1]);
        } catch (...) {
        }
    }
}

} // namespace VertexShading
