/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#include "VertexPaintController.h"

#include "ColorPaletteLibrary.h"
#include "EditModeController.h"
#include "GradientRamp.h"
#include "Manager.h"
#include "SceneOps.h"
#include "SelectionSet.h"
#include "SentryReporter.h"
#include "TexturePaintController.h"
#include "UndoManager.h"
#include "UvSeamData.h"
#include "commands/TransformCommands.h"
#include "commands/VertexPaintCommands.h"

#include <OgreEntity.h>
#include <OgreManualObject.h>
#include <OgreMaterialManager.h>
#include <OgreMesh.h>
#include <OgrePass.h>
#include <OgreSceneManager.h>
#include <OgreSceneNode.h>
#include <OgreTechnique.h>

#include <QJsonArray>

#include <algorithm>
#include <cmath>
#include <QRandomGenerator>
#include <map>
#include <set>

VertexPaintController* VertexPaintController::s_instance = nullptr;

namespace {

Ogre::ColourValue toOgre(const QColor& c)
{
    return Ogre::ColourValue(static_cast<float>(c.redF()), static_cast<float>(c.greenF()),
                             static_cast<float>(c.blueF()), static_cast<float>(c.alphaF()));
}

QColor toQColor(const Ogre::ColourValue& c)
{
    return QColor::fromRgbF(std::clamp(c.r, 0.0f, 1.0f), std::clamp(c.g, 0.0f, 1.0f), std::clamp(c.b, 0.0f, 1.0f),
                            std::clamp(c.a, 0.0f, 1.0f));
}

QString hexOf(const Ogre::ColourValue& c)
{
    return toQColor(c).name(QColor::HexRgb);
}

VertexPaintController::OpResult failure(const QString& msg)
{
    VertexPaintController::OpResult r;
    r.ok = false;
    r.error = msg;
    return r;
}

QJsonArray swatchesJson(const std::vector<VertexPalette::Swatch>& pal)
{
    QJsonArray a;
    for (const auto& s : pal) a.append(QString::fromStdString(ColorPaletteLibrary::swatchToHex(s)));
    return a;
}

QJsonObject summaryJson(const VertexShading::Summary& s)
{
    return QJsonObject{{"smooth", s.smooth}, {"flat", s.flat}, {"textured", s.textured},
                       {"texturedSmooth", s.texturedSmooth}, {"total", s.total}};
}

} // namespace

// =========================================================== singleton

VertexPaintController::VertexPaintController()
{
    // Keep the summary, the face-selection count and the flat-face dot overlay in step with Edit Mode.
    if (auto* edit = EditModeController::instance()) {
        connect(edit, &EditModeController::editModeChanged, this, [this]() { refreshSummary(); });
        connect(edit, &EditModeController::meshDataChanged, this, [this]() { m_wandFaces.clear(); refreshSummary(); });
        connect(edit, &EditModeController::editSelectionChanged, this, [this]() { refreshSummary(); });
    }
    if (auto* sel = SelectionSet::getSingleton())
        connect(sel, &SelectionSet::selectionChanged, this, [this]() {
            Ogre::Entity* e = targetEntity();
            if (!e || e->getName() != m_wandEntity) { m_wandFaces.clear(); m_wandEntity.clear(); }
            refreshSummary();
        });
}

VertexPaintController::~VertexPaintController()
{
    clearOverlay();
}

VertexPaintController* VertexPaintController::instance()
{
    if (!s_instance) s_instance = new VertexPaintController();
    return s_instance;
}

VertexPaintController* VertexPaintController::qmlInstance(QQmlEngine*, QJSEngine*)
{
    auto* p = instance();
    QQmlEngine::setObjectOwnership(p, QQmlEngine::CppOwnership);
    return p;
}

void VertexPaintController::kill()
{
    delete s_instance;
    s_instance = nullptr;
}

// ====================================================== entity operations

std::vector<EditableSubMesh> VertexPaintController::readSubMeshes(Ogre::Entity* entity)
{
    EditableMesh em;
    if (!entity || !em.loadFromEntity(entity)) return {};
    return em.subMeshes();
}

bool VertexPaintController::resolveFaces(const std::vector<EditableSubMesh>& subs, const std::vector<int>& globalFaces,
                                         bool allIfEmpty, std::vector<VertexPaint::FaceRef>* out, QString* error)
{
    out->clear();
    if (globalFaces.empty()) {
        if (!allIfEmpty) {
            if (error) *error = QStringLiteral("no faces given");
            return false;
        }
        *out = VertexPaint::allFaces(subs);
        return true;
    }
    for (int g : globalFaces) {
        VertexPaint::FaceRef r;
        if (g < 0 || !VertexPaint::resolveGlobalFace(subs, static_cast<size_t>(g), &r)) {
            if (error)
                *error = QStringLiteral("face index %1 out of range (mesh has %2 faces)")
                             .arg(g).arg(VertexPaint::totalFaces(subs));
            return false;
        }
        out->push_back(r);
    }
    return true;
}

VertexPaintController::OpResult VertexPaintController::editEntity(Ogre::Entity* entity, const QString& undoText,
                                                                  const QString& breadcrumb, bool undoable,
                                                                  const EditFn& fn)
{
    if (!entity) return failure(QStringLiteral("no mesh entity"));
    SentryReporter::addBreadcrumb(breadcrumb, undoText);

    // Edit Mode owns a live EditableMesh of the same entity: edit THAT one so the
    // two never diverge, and push the command Edit Mode itself uses.
    auto* edit = EditModeController::instance();
    EditableMesh local;
    EditableMesh* em = &local;
    const bool viaEditMode = edit && edit->isEditModeActive() && edit->editEntity() == entity && edit->currentMesh();
    if (viaEditMode) {
        em = edit->currentMesh();
    } else if (!local.loadFromEntity(entity)) {
        return failure(QStringLiteral("could not read the mesh"));
    }

    std::vector<EditableSubMesh> before = em->subMeshes();
    std::vector<EditableSubMesh> work = before;
    OpResult r;
    bool topology = false;
    QString err;
    if (!fn(work, &topology, &err)) {
        r.ok = false;
        r.error = err.isEmpty() ? QStringLiteral("operation failed") : err;
        return r;
    }
    if (!err.isEmpty()) r.error = err; // advisory note

    // "changed" = the vertex data / topology / modes differ from before.
    bool changed = topology || work.size() != before.size();
    for (size_t i = 0; i < work.size() && !changed; ++i) {
        const auto& a = work[i];
        const auto& b = before[i];
        if (a.vertices.size() != b.vertices.size() || a.faceShading != b.faceShading) { changed = true; break; }
        for (size_t v = 0; v < a.vertices.size(); ++v)
            if (a.vertices[v].hasColor != b.vertices[v].hasColor || a.vertices[v].color != b.vertices[v].color) {
                changed = true;
                break;
            }
    }
    r.changed = changed;
    r.topologyChanged = topology;
    if (!changed) return r;

    em->subMeshes() = work;
    if (topology) {
        em->resizeEntityBuffers(entity);
        EditModeController::rewriteEntityAfterTopologyChange(entity);
    } else {
        em->ensureVertexColorBuffers(entity);
        em->commitVertexColorsToEntity(entity);
        UvSeamData::writeBindingsToMesh(entity->getMesh().get(), em->subMeshes()); // shading metadata
    }
    TexturePaintController::forgetPaintMeshFor(entity);

    if (undoable && UndoManager::getSingleton()) {
        if (viaEditMode) {
            const auto selV = edit->selectedVertices();
            const auto selE = edit->selectedEdges();
            const auto selF = edit->selectedFaces();
            UndoManager::getSingleton()->push(new EditMeshTopologyCommand(std::move(before), work, selV, selE, selF,
                                                                          selV, selE, selF, undoText));
        } else {
            UndoManager::getSingleton()->push(
                new VertexPaintSnapshotCommand(entity->getName(), std::move(before), std::move(work), undoText));
        }
    }
    if (auto* inst = s_instance) emit inst->summaryChanged();
    return r;
}

QJsonObject VertexPaintController::shadingSummaryJson(Ogre::Entity* entity)
{
    const auto subs = readSubMeshes(entity);
    QJsonObject o = summaryJson(VertexShading::summarize(subs));
    QJsonArray per;
    for (const auto& s : subs) per.append(summaryJson(VertexShading::summarize(s)));
    o["submeshes"] = per;
    o["hasVertexAlpha"] = VertexBake::hasVertexAlpha(subs);
    return o;
}

VertexPaintController::OpResult VertexPaintController::applyImportedShading(
    Ogre::Entity* entity, const std::vector<std::vector<uint8_t>>& modesPerSubmesh)
{
    return editEntity(entity, QStringLiteral("Import Face Shading"), QStringLiteral("paint.vertex.shading_mode"),
                      /*undoable=*/false, [&](std::vector<EditableSubMesh>& subs, bool* topology, QString*) {
        for (size_t si = 0; si < subs.size() && si < modesPerSubmesh.size(); ++si) {
            EditableSubMesh& sub = subs[si];
            if (modesPerSubmesh[si].empty()) continue; // nothing recorded for this submesh: leave it unauthored
            const size_t n = VertexShading::faceCount(sub);
            sub.faceShading.assign(n, 0); // "authored": every face has an explicit mode (Smooth unless listed)
            std::vector<size_t> flat, textured, texturedSmooth;
            for (size_t f = 0; f < n && f < modesPerSubmesh[si].size(); ++f) {
                switch (modesPerSubmesh[si][f]) {
                case static_cast<uint8_t>(FaceShadingMode::Flat): flat.push_back(f); break;
                case static_cast<uint8_t>(FaceShadingMode::Textured): textured.push_back(f); break;
                case static_cast<uint8_t>(FaceShadingMode::TexturedSmooth): texturedSmooth.push_back(f); break;
                default: break;
                }
            }
            const size_t before = sub.vertices.size();
            if (!flat.empty()) VertexShading::setModes(sub, flat, FaceShadingMode::Flat);
            if (!textured.empty()) VertexShading::setModes(sub, textured, FaceShadingMode::Textured);
            if (!texturedSmooth.empty()) VertexShading::setModes(sub, texturedSmooth, FaceShadingMode::TexturedSmooth);
            if (sub.vertices.size() != before) *topology = true;
        }
        return true;
    });
}

VertexPaintController::OpResult VertexPaintController::setShadingMode(Ogre::Entity* entity, const std::vector<int>& faces,
                                                                      FaceShadingMode mode, bool flattenColour,
                                                                      bool undoable)
{
    int changedFaces = 0;
    OpResult r = editEntity(entity, QStringLiteral("Set Face Shading (%1)").arg(VertexShading::modeId(mode)),
                            QStringLiteral("paint.vertex.shading_mode"), undoable,
                            [&](std::vector<EditableSubMesh>& subs, bool* topology, QString* err) {
        std::vector<VertexPaint::FaceRef> refs;
        if (!resolveFaces(subs, faces, false, &refs, err)) return false;
        std::map<size_t, std::vector<size_t>> bySub;
        for (const auto& f : refs) bySub[f.sub].push_back(f.face);
        for (auto& [si, list] : bySub) {
            for (size_t f : list)
                if (VertexShading::modeOf(subs[si], f) != mode) ++changedFaces;
            const size_t before = subs[si].vertices.size();
            const auto res = VertexShading::setModes(subs[si], list, mode);
            if (!res.ok) { *err = QString::fromStdString(res.error); return false; }
            if (res.verticesSplit || res.verticesMerged || subs[si].vertices.size() != before) *topology = true;
            if (flattenColour && VertexShading::isFlatLike(mode)) {
                for (size_t f : list) VertexShading::flattenFace(subs[si], f);
                if (subs[si].vertices.size() != before) *topology = true;
            }
        }
        return true;
    });
    r.details["facesChanged"] = changedFaces;
    r.details["mode"] = QString::fromLatin1(VertexShading::modeId(mode));
    return r;
}

VertexPaintController::OpResult VertexPaintController::fillFaces(Ogre::Entity* entity, const std::vector<int>& faces,
                                                                 const QColor& colour, uint8_t channels, bool undoable)
{
    int filled = 0;
    OpResult r = editEntity(entity, QStringLiteral("Vertex Fill"), QStringLiteral("paint.vertex.fill.face"), undoable,
                            [&](std::vector<EditableSubMesh>& subs, bool* topology, QString* err) {
        std::vector<VertexPaint::FaceRef> refs;
        if (!resolveFaces(subs, faces, false, &refs, err)) return false;
        const auto res = VertexPaint::fillFacesSolid(subs, refs, toOgre(colour), channels);
        filled = res.facesFilled;
        *topology = res.topologyChanged;
        return true;
    });
    r.details["facesFilled"] = filled;
    return r;
}

VertexPaintController::OpResult VertexPaintController::fillByMode(Ogre::Entity* entity, const QString& mode,
                                                                  const std::vector<int>& faces, const QColor& colour,
                                                                  const VertexPaint::IslandOptions& island, bool undoable)
{
    if (mode != QLatin1String("face") && mode != QLatin1String("selection") && mode != QLatin1String("island")
        && mode != QLatin1String("material"))
        return failure(QStringLiteral("fill mode must be one of: face, selection, island, material"));
    int filled = 0;
    OpResult r = editEntity(entity, QStringLiteral("Vertex Fill (%1)").arg(mode),
                            QStringLiteral("paint.vertex.fill.") + mode, undoable,
                            [&](std::vector<EditableSubMesh>& subs, bool* topology, QString* err) {
        std::vector<VertexPaint::FaceRef> refs;
        if (!resolveFaces(subs, faces, false, &refs, err)) return false;
        std::vector<VertexPaint::FaceRef> target;
        if (mode == QLatin1String("island")) {
            for (const auto& seed : refs)
                for (const auto& f : VertexPaint::selectIsland(subs, seed, island)) target.push_back(f);
        } else if (mode == QLatin1String("material")) {
            for (const auto& seed : refs)
                for (const auto& f : VertexPaint::facesByMaterial(subs, seed.sub)) target.push_back(f);
        } else {
            target = refs;
        }
        const auto res = VertexPaint::fillFacesSolid(subs, target, toOgre(colour));
        filled = res.facesFilled;
        *topology = res.topologyChanged;
        return true;
    });
    r.details["facesFilled"] = filled;
    r.details["mode"] = mode;
    return r;
}

VertexPaintController::OpResult VertexPaintController::fillRandomPalette(
    Ogre::Entity* entity, const std::vector<int>& faces, const std::vector<VertexPalette::Swatch>& palette,
    uint32_t seed, bool undoable)
{
    if (palette.empty()) return failure(QStringLiteral("palette is empty"));
    int filled = 0;
    OpResult r = editEntity(entity, QStringLiteral("Vertex Fill (random palette)"),
                            QStringLiteral("paint.vertex.fill.random_palette"), undoable,
                            [&](std::vector<EditableSubMesh>& subs, bool* topology, QString* err) {
        std::vector<VertexPaint::FaceRef> refs;
        if (!resolveFaces(subs, faces, true, &refs, err)) return false;
        std::vector<Ogre::ColourValue> cols;
        for (const auto& s : palette) cols.emplace_back(s.r / 255.0f, s.g / 255.0f, s.b / 255.0f, 1.0f);
        const auto res = VertexPaint::fillFacesRandomPalette(subs, refs, cols, seed);
        filled = res.facesFilled;
        *topology = res.topologyChanged;
        return true;
    });
    r.details["facesFilled"] = filled;
    r.details["seed"] = static_cast<double>(seed);
    return r;
}

VertexPaintController::OpResult VertexPaintController::fillGradient(Ogre::Entity* entity, const std::vector<int>& faces,
                                                                    const QColor& from, const QColor& to,
                                                                    VertexPaint::GradientShape shape, bool undoable)
{
    int filled = 0;
    OpResult r = editEntity(entity, QStringLiteral("Vertex Fill (gradient)"),
                            QStringLiteral("paint.vertex.fill.gradient"), undoable,
                            [&](std::vector<EditableSubMesh>& subs, bool* topology, QString* err) {
        std::vector<VertexPaint::FaceRef> refs;
        if (!resolveFaces(subs, faces, true, &refs, err)) return false;
        if (refs.empty()) { *err = QStringLiteral("no faces to fill"); return false; }
        // Anchor = the selection's centroid-most extreme: the centroid nearest the bounding-box minimum corner.
        Ogre::Vector3 mn(1e30f, 1e30f, 1e30f);
        for (const auto& f : refs) mn.makeFloor(VertexPaint::faceCentroid(subs[f.sub], f.face));
        Ogre::Vector3 anchor = mn;
        float bd = 1e30f;
        for (const auto& f : refs) {
            const Ogre::Vector3 c = VertexPaint::faceCentroid(subs[f.sub], f.face);
            const float d = c.squaredDistance(mn);
            if (d < bd) { bd = d; anchor = c; }
        }
        const GradientRamp::Ramp ramp = GradientRamp::fromFgBg(
            {static_cast<float>(from.redF()), static_cast<float>(from.greenF()), static_cast<float>(from.blueF()), 1.0f},
            {static_cast<float>(to.redF()), static_cast<float>(to.greenF()), static_cast<float>(to.blueF()), 1.0f});
        const auto res = VertexPaint::fillFacesGradient(subs, refs, ramp, anchor, shape);
        filled = res.facesFilled;
        *topology = res.topologyChanged;
        return true;
    });
    r.details["facesFilled"] = filled;
    return r;
}

VertexPaintController::OpResult VertexPaintController::extractPalette(Ogre::Entity* entity, int count,
                                                                      VertexPalette::Algorithm algo)
{
    OpResult r;
    if (!entity) return failure(QStringLiteral("no mesh entity"));
    SentryReporter::addBreadcrumb(QStringLiteral("paint.vertex.palette_extract"),
                                  QStringLiteral("count=%1").arg(count));
    const auto subs = readSubMeshes(entity);
    if (subs.empty()) return failure(QStringLiteral("could not read the mesh"));
    const auto pal = VertexPalette::extract(VertexPalette::collectMeshColours(subs), std::clamp(count, 1, 256), algo);
    if (pal.empty()) return failure(QStringLiteral("the mesh has no colours to extract"));
    r.details["swatches"] = swatchesJson(pal);
    r.details["count"] = static_cast<int>(pal.size());
    return r;
}

VertexPaintController::OpResult VertexPaintController::quantizeToPalette(
    Ogre::Entity* entity, const std::vector<VertexPalette::Swatch>& palette, VertexPalette::Metric metric, bool undoable)
{
    if (palette.empty()) return failure(QStringLiteral("palette is empty"));
    int vertices = 0;
    OpResult r = editEntity(entity, QStringLiteral("Quantize Vertex Colours"),
                            QStringLiteral("paint.vertex.palette_quantize"), undoable,
                            [&](std::vector<EditableSubMesh>& subs, bool*, QString* err) {
        const auto res = VertexPalette::quantizeToPalette(subs, palette, metric);
        if (!res.ok) { *err = QString::fromStdString(res.error); return false; }
        vertices = res.verticesChanged;
        return true;
    });
    r.details["verticesChanged"] = vertices;
    return r;
}

VertexPaintController::OpResult VertexPaintController::quantizeToPs1(Ogre::Entity* entity, bool undoable)
{
    int vertices = 0;
    OpResult r = editEntity(entity, QStringLiteral("Quantize to PS1 15-bit"),
                            QStringLiteral("paint.vertex.palette_quantize"), undoable,
                            [&](std::vector<EditableSubMesh>& subs, bool*, QString*) {
        vertices = VertexPalette::quantizeToPs1(subs);
        return true;
    });
    r.details["verticesChanged"] = vertices;
    return r;
}

VertexPaintController::OpResult VertexPaintController::bakeAo(Ogre::Entity* entity, const VertexBake::AoOptions& opt,
                                                              bool undoable)
{
    VertexBake::BakeResult br;
    OpResult r = editEntity(entity, QStringLiteral("Bake AO to Vertices"), QStringLiteral("paint.vertex.bake_ao"),
                            undoable, [&](std::vector<EditableSubMesh>& subs, bool*, QString* err) {
        br = VertexBake::bakeAo(subs, opt);
        if (!br.ok) { *err = QString::fromStdString(br.error); return false; }
        return true;
    });
    r.details["verticesBaked"] = br.verticesBaked;
    r.details["minOcclusion"] = br.minValue;
    return r;
}

VertexPaintController::OpResult VertexPaintController::bakeDirt(Ogre::Entity* entity, const VertexBake::DirtOptions& opt,
                                                                bool undoable)
{
    VertexBake::BakeResult br;
    OpResult r = editEntity(entity, QStringLiteral("Bake Dirt to Vertices"), QStringLiteral("paint.vertex.bake_dirt"),
                            undoable, [&](std::vector<EditableSubMesh>& subs, bool*, QString*) {
        br = VertexBake::bakeDirt(subs, opt);
        return true;
    });
    r.details["verticesDirtied"] = br.verticesBaked;
    return r;
}

VertexPaintController::OpResult VertexPaintController::resetAlpha(Ogre::Entity* entity, bool undoable)
{
    int n = 0;
    OpResult r = editEntity(entity, QStringLiteral("Reset Vertex Alpha"), QStringLiteral("paint.vertex.alpha"),
                            undoable, [&](std::vector<EditableSubMesh>& subs, bool*, QString*) {
        n = VertexBake::resetAlpha(subs, 1.0f);
        return true;
    });
    r.details["verticesChanged"] = n;
    return r;
}

VertexPaintController::OpResult VertexPaintController::eyedropper(Ogre::Entity* entity, int face, const QJsonObject& where)
{
    if (!entity) return failure(QStringLiteral("no mesh entity"));
    SentryReporter::addBreadcrumb(QStringLiteral("paint.vertex.eyedropper"), QStringLiteral("face=%1").arg(face));
    const auto subs = readSubMeshes(entity);
    VertexPaint::FaceRef ref;
    if (face < 0 || !VertexPaint::resolveGlobalFace(subs, static_cast<size_t>(face), &ref))
        return failure(QStringLiteral("face index %1 out of range (mesh has %2 faces)").arg(face).arg(VertexPaint::totalFaces(subs)));
    VertexPaint::Sample s;
    if (where.contains(QStringLiteral("barycentric"))) {
        const QJsonArray b = where.value(QStringLiteral("barycentric")).toArray();
        if (b.size() != 3) return failure(QStringLiteral("'barycentric' must be three numbers"));
        s = VertexPaint::sampleFaceBarycentric(subs, ref, static_cast<float>(b[0].toDouble()),
                                               static_cast<float>(b[1].toDouble()), static_cast<float>(b[2].toDouble()));
    } else if (where.contains(QStringLiteral("point"))) {
        const QJsonArray p = where.value(QStringLiteral("point")).toArray();
        if (p.size() != 3) return failure(QStringLiteral("'point' must be three numbers"));
        const Ogre::Vector3 pt(static_cast<float>(p[0].toDouble()), static_cast<float>(p[1].toDouble()),
                               static_cast<float>(p[2].toDouble()));
        s = where.value(QStringLiteral("nearest_corner")).toBool() ? VertexPaint::sampleNearestCorner(subs, ref, pt)
                                                                    : VertexPaint::sampleFace(subs, ref, pt);
    } else {
        s = VertexPaint::sampleFace(subs, ref, VertexPaint::faceCentroid(subs[ref.sub], ref.face));
    }
    if (!s.ok) return failure(QString::fromStdString(s.error));
    OpResult r;
    r.details["colour"] = hexOf(s.colour);
    r.details["alpha"] = s.colour.a;
    r.details["mode"] = QString::fromLatin1(VertexShading::modeId(s.mode));
    return r;
}

std::vector<VertexPalette::Swatch> VertexPaintController::paletteByName(const QString& name)
{
    for (const auto& p : ColorPaletteLibrary::allPalettes())
        if (QString::fromStdString(p.name).compare(name, Qt::CaseInsensitive) == 0) return p.swatches;
    return {};
}

// ============================================================ live brush

void VertexPaintController::setStrokeShading(int s)
{
    const auto v = static_cast<VertexPaint::StrokeShading>(std::clamp(s, 0, 2));
    if (v == m_strokeShading) return;
    m_strokeShading = v;
    SentryReporter::addBreadcrumb(QStringLiteral("paint.vertex.stroke_override"),
                                  QString::fromLatin1(VertexPaint::strokeShadingId(v)));
    emit settingsChanged();
}

void VertexPaintController::setChannelMode(const QString& id)
{
    uint8_t m = 0;
    if (!VertexPaint::channelsFromId(id.toStdString(), &m) || id == m_channelMode) return;
    m_channelMode = id;
    SentryReporter::addBreadcrumb(QStringLiteral("paint.vertex.brush.channel"), id);
    emit settingsChanged();
}

void VertexPaintController::setPenPressure(double p)
{
    p = std::clamp(p, 0.0, 1.0);
    if (std::abs(p - m_penPressure) < 1e-9) return;
    m_penPressure = p;
    emit settingsChanged();
}

void VertexPaintController::setConstrainToPalette(bool on)
{
    if (on == m_constrain) return;
    m_constrain = on;
    if (on) m_constrainPalette = paletteByName(m_activePalette);
    SentryReporter::addBreadcrumb(QStringLiteral("paint.vertex.brush.constrain_palette"), on ? "on" : "off");
    emit settingsChanged();
}

void VertexPaintController::setActivePalette(const QString& name)
{
    if (name == m_activePalette) return;
    m_activePalette = name;
    m_constrainPalette = paletteByName(name);
    emit settingsChanged();
}

void VertexPaintController::setEyedropperNearestCorner(bool on)
{
    if (on == m_nearestCorner) return;
    m_nearestCorner = on;
    emit settingsChanged();
}

void VertexPaintController::setShowShadingOverlay(bool on)
{
    if (on == m_showOverlay) return;
    m_showOverlay = on;
    SentryReporter::addBreadcrumb(QStringLiteral("ui.action"),
                                  QStringLiteral("Show face shading mode: %1").arg(on ? "on" : "off"));
    refreshOverlay();
    emit settingsChanged();
}

void VertexPaintController::beginVertexStroke()
{
    m_strokePath = 0.0f;
    m_haveLastDab = false;
}

bool VertexPaintController::paintDab(EditableMesh& mesh, Ogre::Entity* entity, VertexPaint::BrushParams p,
                                     int symmetryAxes, const Ogre::Vector3& pivot, bool* topologyChanged)
{
    if (!entity) return false;
    p.shading = m_strokeShading;
    uint8_t ch = VertexPaint::ChAll;
    VertexPaint::channelsFromId(m_channelMode.toStdString(), &ch);
    p.channels = ch;
    p.pressure = static_cast<float>(m_penPressure);

    if (m_constrain && !m_constrainPalette.empty()) {
        const VertexPalette::Swatch snapped = m_constrainPalette[static_cast<size_t>(
            VertexPalette::nearestIndex(m_constrainPalette, VertexPalette::toSwatch(p.colour), VertexPalette::Metric::Rgb))];
        p.colour = Ogre::ColourValue(snapped.r / 255.0f, snapped.g / 255.0f, snapped.b / 255.0f, p.colour.a);
    }
    if (p.useColourSource) {
        if (m_haveLastDab) m_strokePath += m_lastDab.distance(p.center);
        p.colourSource.strokeT = BrushEngine::linearStrokeT(m_strokePath, std::max(p.radius * 4.0f, 1e-4f));
    }
    m_lastDab = p.center;
    m_haveLastDab = true;

    const auto r = VertexPaint::applyBrushSymmetric(mesh.subMeshes(), p, pivot, symmetryAxes);
    if (topologyChanged && r.topologyChanged) *topologyChanged = true;
    if (!r.changed) return false;

    if (r.topologyChanged) {
        mesh.resizeEntityBuffers(entity);
        EditModeController::rewriteEntityAfterTopologyChange(entity);
    } else {
        mesh.commitVertexColorsToEntity(entity);
        if (p.shading != VertexPaint::StrokeShading::Inherit)
            UvSeamData::writeBindingsToMesh(entity->getMesh().get(), mesh.subMeshes());
    }
    return true;
}

void VertexPaintController::setWandMode(const QString& id)
{
    static const QStringList ok{QStringLiteral("face"), QStringLiteral("island"), QStringLiteral("material"), QStringLiteral("sharp"), QStringLiteral("colour")};
    if (!ok.contains(id) || id == m_wandMode) return;
    m_wandMode = id;
    emit settingsChanged();
}

void VertexPaintController::setWandSharpAngle(int deg)
{
    deg = std::clamp(deg, 1, 120);
    if (deg == m_wandSharp) return;
    m_wandSharp = deg;
    emit settingsChanged();
}

void VertexPaintController::setFillMode(const QString& id)
{
    static const QStringList ok{QStringLiteral("solid"), QStringLiteral("random"), QStringLiteral("linear"), QStringLiteral("radial")};
    if (!ok.contains(id) || id == m_fillMode) return;
    m_fillMode = id;
    emit settingsChanged();
}

void VertexPaintController::fillSelectionWithMode()
{
    if (m_fillMode == QLatin1String("random"))
        fillSelectionRandomPalette(m_activePalette, static_cast<int>(QRandomGenerator::global()->bounded(100000)));
    else if (m_fillMode == QLatin1String("linear")) fillSelectionGradient(false);
    else if (m_fillMode == QLatin1String("radial")) fillSelectionGradient(true);
    else fillSelection();
}

bool VertexPaintController::bucketFill(const EditableMesh& mesh, Ogre::Entity* entity, const Ogre::Vector3& pt)
{
    if (!entity) return false;
    bool created = false;
    if (editSelectionAsFaces(entity).empty()) {
        if (!wandSelect(mesh, entity, pt, 0)) return false;
        created = true;
    }
    fillSelectionWithMode();
    auto* edit = EditModeController::instance();
    const bool inEdit = edit && edit->isEditModeActive() && edit->editEntity() == entity;
    if (created && !inEdit) clearWandSelection();   // the bucket's own region is not left selected
    return true;
}

void VertexPaintController::clearWandSelection()
{
    m_wandFaces.clear();
    m_wandEntity.clear();
    refreshOverlay();
    emit summaryChanged();
}

bool VertexPaintController::wandSelect(const EditableMesh& mesh, Ogre::Entity* entity, const Ogre::Vector3& pt, int combine)
{
    if (!entity) return false;
    const auto& subs = mesh.subMeshes();
    VertexPaint::FaceRef seed;
    if (!VertexPaint::faceAtLocalPoint(subs, pt, &seed)) return false;

    std::vector<VertexPaint::FaceRef> refs;
    if (m_wandMode == QLatin1String("face")) {
        refs.push_back(seed);
    } else if (m_wandMode == QLatin1String("material")) {
        refs = VertexPaint::facesByMaterial(subs, seed.sub);
    } else {
        VertexPaint::IslandOptions opt;
        opt.stopAtShadingBoundary = false;
        opt.stopAtMaterialBoundary = true;
        opt.stopAtSharpEdge = (m_wandMode == QLatin1String("sharp"));
        opt.sharpAngleDeg = static_cast<float>(m_wandSharp);
        if (m_wandMode == QLatin1String("colour")) opt.colourTolerance = static_cast<float>(wandTolerance());
        refs = VertexPaint::selectIsland(subs, seed, opt);
    }
    SentryReporter::addBreadcrumb(QStringLiteral("paint.vertex.wand"),
                                  QStringLiteral("%1 %2 faces").arg(m_wandMode).arg(refs.size()));

    auto* edit = EditModeController::instance();
    const bool inEdit = edit && edit->isEditModeActive() && edit->editEntity() == entity && edit->currentMesh();
    if (inEdit) {
        // Edit Mode owns the selection: translate face refs to its global triangle indices.
        std::vector<size_t> triBase, faceBase;
        size_t tb = 0, fb = 0;
        for (const auto& s : subs) { triBase.push_back(tb); faceBase.push_back(fb); tb += s.triangles.size(); fb += VertexShading::faceCount(s); }
        // face -> its triangles (global indices), built once per submesh in one pass
        std::vector<std::vector<std::vector<int>>> trisOfFace(subs.size());
        for (size_t si = 0; si < subs.size(); ++si) {
            const auto& s = subs[si];
            trisOfFace[si].resize(VertexShading::faceCount(s));
            for (size_t t = 0; t < s.triangles.size(); ++t) {
                size_t f0 = 0, n = 0;
                const int fi = s.faces.empty() ? static_cast<int>(t) : faceIndexForTriangle(s, t, &f0, &n);
                if (fi >= 0 && static_cast<size_t>(fi) < trisOfFace[si].size())
                    trisOfFace[si][fi].push_back(static_cast<int>(triBase[si] + t));
            }
        }
        bool first = (combine == 0);
        size_t done = 0;
        for (const auto& r : refs) {
            ++done;
            const auto& tris = trisOfFace[r.sub][r.face];
            if (tris.empty()) continue;
            if (combine == 2) { for (int t : tris) edit->deselectFace(t); continue; }
            edit->selectFace(tris.front(), !first, done == refs.size());
            first = false;
        }
        refreshSummary();
        return true;
    }

    if (m_wandEntity != entity->getName() || combine == 0) m_wandFaces.clear();
    m_wandEntity = entity->getName();
    std::vector<size_t> faceBase;
    size_t fb = 0;
    for (const auto& s : subs) { faceBase.push_back(fb); fb += VertexShading::faceCount(s); }
    for (const auto& r : refs) {
        const int g = static_cast<int>(faceBase[r.sub] + r.face);
        if (combine == 2) m_wandFaces.erase(g); else m_wandFaces.insert(g);
    }
    refreshOverlay();
    emit summaryChanged();
    return true;
}

bool VertexPaintController::eyedrop(const EditableMesh& mesh, const Ogre::Vector3& pt, QColor* out)
{
    VertexPaint::FaceRef ref;
    if (!VertexPaint::faceAtLocalPoint(mesh.subMeshes(), pt, &ref)) return false;
    const auto s = m_nearestCorner ? VertexPaint::sampleNearestCorner(mesh.subMeshes(), ref, pt)
                                   : VertexPaint::sampleFace(mesh.subMeshes(), ref, pt);
    if (!s.ok) return false;
    SentryReporter::addBreadcrumb(QStringLiteral("paint.vertex.eyedropper"),
                                  QStringLiteral("%1 %2").arg(QString::fromLatin1(VertexShading::modeId(s.mode)), hexOf(s.colour)));
    if (out) *out = toQColor(s.colour);
    return true;
}

void VertexPaintController::finishStroke(Ogre::Entity* entity, std::vector<EditableSubMesh> before,
                                         const std::vector<EditableSubMesh>& after)
{
    if (!entity || !UndoManager::getSingleton()) return;
    SentryReporter::addBreadcrumb(QStringLiteral("paint.vertex.brush.stroke"), QStringLiteral("end"));
    UndoManager::getSingleton()->push(
        new VertexPaintSnapshotCommand(entity->getName(), std::move(before), after, QStringLiteral("Vertex Paint")));
    refreshSummary();
}

// ================================================================== GUI

Ogre::Entity* VertexPaintController::targetEntity() const
{
    auto* sel = SelectionSet::getSingleton();
    if (!sel) return nullptr;
    const auto ents = sel->getResolvedEntities();
    return ents.isEmpty() ? nullptr : ents.first();
}

bool VertexPaintController::hasMeshSelection() const { return targetEntity() != nullptr; }

std::vector<int> VertexPaintController::editSelectionAsFaces(Ogre::Entity* entity) const
{
    std::vector<int> out;
    auto* edit = EditModeController::instance();
    if (!edit || !edit->isEditModeActive() || edit->editEntity() != entity || !edit->currentMesh()) {
        // Outside Edit Mode the Magic Wand keeps its own selection.
        if (entity && entity->getName() == m_wandEntity) out.assign(m_wandFaces.begin(), m_wandFaces.end());
        return out;
    }
    const auto& subs = edit->currentMesh()->subMeshes();
    std::set<int> faces; // global FACE indices (de-duplicated: several triangles can map to one n-gon)
    for (int tri : edit->selectedFaces()) {
        int base = 0, faceBase = 0;
        for (const auto& sub : subs) {
            const int nt = static_cast<int>(sub.triangles.size());
            if (tri < base + nt) {
                size_t first = 0, count = 0;
                const int f = faceIndexForTriangle(sub, static_cast<size_t>(tri - base), &first, &count);
                faces.insert(faceBase + (f >= 0 ? f : tri - base));
                break;
            }
            base += nt;
            faceBase += static_cast<int>(VertexShading::faceCount(sub));
        }
    }
    out.assign(faces.begin(), faces.end());
    return out;
}

int VertexPaintController::selectedFaceCount() const
{
    auto* e = targetEntity();
    return e ? static_cast<int>(editSelectionAsFaces(e).size()) : 0;
}

QString VertexPaintController::shadingSummary() const
{
    return m_summary;
}

void VertexPaintController::refreshSummary()
{
    QString text;
    if (auto* e = targetEntity()) {
        const auto s = VertexShading::summarize(readSubMeshes(e));
        text = QStringLiteral("Smooth: %1 / Flat: %2 / Textured: %3 / Textured smooth: %4")
                   .arg(s.smooth).arg(s.flat).arg(s.textured).arg(s.texturedSmooth);
    }
    m_summary = text;
    refreshOverlay();
    emit summaryChanged();
}

void VertexPaintController::report(const OpResult& r, const QString& okText)
{
    m_statusError = !r.ok;
    m_status = r.ok ? okText : r.error;
    emit statusChanged();
    refreshSummary();
}

void VertexPaintController::setSelectedFacesShading(const QString& modeId)
{
    FaceShadingMode mode;
    if (!VertexShading::modeFromId(modeId.toStdString(), &mode)) {
        report(failure(QStringLiteral("unknown shading mode '%1'").arg(modeId)), {});
        return;
    }
    Ogre::Entity* e = targetEntity();
    if (!e) { report(failure(QStringLiteral("select a mesh first")), {}); return; }
    const auto faces = editSelectionAsFaces(e);
    if (faces.empty()) {
        report(failure(QStringLiteral("select faces with the Magic Wand (or in Edit Mode) first")), {});
        return;
    }
    const OpResult r = setShadingMode(e, faces, mode, /*flattenColour=*/true);
    report(r, QStringLiteral("%1 face(s) set to %2").arg(r.details.value("facesChanged").toInt()).arg(modeId));
}

namespace {
QColor paintColourNow()
{
    auto* em = EditModeController::instance();
    return em ? em->vertexPaintColor() : QColor(255, 0, 0);
}
} // namespace

void VertexPaintController::fillSelection()
{
    Ogre::Entity* e = targetEntity();
    if (!e) { report(failure(QStringLiteral("select a mesh first")), {}); return; }
    const auto faces = editSelectionAsFaces(e);
    if (faces.empty()) { report(failure(QStringLiteral("select faces with the Magic Wand (or in Edit Mode) first")), {}); return; }
    const OpResult r = fillFaces(e, faces, paintColourNow());
    report(r, QStringLiteral("Filled %1 face(s)").arg(r.details.value("facesFilled").toInt()));
}

void VertexPaintController::fillSelectionRandomPalette(const QString& paletteName, int seed)
{
    Ogre::Entity* e = targetEntity();
    if (!e) { report(failure(QStringLiteral("select a mesh first")), {}); return; }
    const auto faces = editSelectionAsFaces(e);
    if (faces.empty()) { report(failure(QStringLiteral("select faces with the Magic Wand (or in Edit Mode) first")), {}); return; }
    const auto pal = paletteByName(paletteName.isEmpty() ? m_activePalette : paletteName);
    const OpResult r = fillRandomPalette(e, faces, pal, static_cast<uint32_t>(std::max(seed, 0)));
    report(r, QStringLiteral("Filled %1 face(s) from the palette").arg(r.details.value("facesFilled").toInt()));
}

void VertexPaintController::fillSelectionGradient(bool radial)
{
    Ogre::Entity* e = targetEntity();
    if (!e) { report(failure(QStringLiteral("select a mesh first")), {}); return; }
    const auto faces = editSelectionAsFaces(e);
    if (faces.empty()) { report(failure(QStringLiteral("select faces with the Magic Wand (or in Edit Mode) first")), {}); return; }
    auto* em = EditModeController::instance();
    const QColor bg = em ? em->vertexPaintBackgroundColor() : QColor(0, 0, 0);
    const OpResult r = fillGradient(e, faces, paintColourNow(), bg,
                                    radial ? VertexPaint::GradientShape::Radial : VertexPaint::GradientShape::Linear);
    report(r, QStringLiteral("Gradient-filled %1 face(s)").arg(r.details.value("facesFilled").toInt()));
}

void VertexPaintController::extractPaletteFromMesh(int count, const QString& algorithm, const QString& paletteName)
{
    Ogre::Entity* e = targetEntity();
    if (!e) { report(failure(QStringLiteral("select a mesh first")), {}); return; }
    VertexPalette::Algorithm algo = VertexPalette::Algorithm::MedianCut;
    VertexPalette::algorithmFromId(algorithm.toStdString(), &algo);
    const OpResult r = extractPalette(e, count, algo);
    if (!r.ok) { report(r, {}); return; }
    ColorPaletteLibrary::Palette pal;
    pal.name = (paletteName.isEmpty() ? QStringLiteral("Extracted from mesh") : paletteName).toStdString();
    for (const QJsonValue& v : r.details.value("swatches").toArray()) {
        ColorPaletteLibrary::Swatch s;
        if (ColorPaletteLibrary::swatchFromHex(v.toString().toStdString(), s)) pal.swatches.push_back(s);
    }
    const bool saved = !ColorPaletteLibrary::saveCustom(pal).empty();
    m_activePalette = QString::fromStdString(pal.name);
    m_constrainPalette = pal.swatches;
    emit settingsChanged();
    report(r, saved ? QStringLiteral("Saved palette '%1' (%2 colours)").arg(m_activePalette).arg(pal.swatches.size())
                    : QStringLiteral("Extracted %1 colours (could not save the palette file)").arg(pal.swatches.size()));
}

void VertexPaintController::quantizeMeshToPalette(const QString& paletteName, const QString& metric)
{
    Ogre::Entity* e = targetEntity();
    if (!e) { report(failure(QStringLiteral("select a mesh first")), {}); return; }
    VertexPalette::Metric m = VertexPalette::Metric::Rgb;
    VertexPalette::metricFromId(metric.toStdString(), &m);
    const auto pal = paletteByName(paletteName.isEmpty() ? m_activePalette : paletteName);
    const OpResult r = quantizeToPalette(e, pal, m);
    report(r, QStringLiteral("Quantised %1 vertex colour(s)").arg(r.details.value("verticesChanged").toInt()));
}

void VertexPaintController::quantizeMeshToPs1()
{
    Ogre::Entity* e = targetEntity();
    if (!e) { report(failure(QStringLiteral("select a mesh first")), {}); return; }
    const OpResult r = quantizeToPs1(e);
    report(r, QStringLiteral("Rounded %1 colour(s) to PS1 15-bit").arg(r.details.value("verticesChanged").toInt()));
}

void VertexPaintController::bakeAmbientOcclusion(int samples, double distancePct, const QString& target, bool multiply)
{
    Ogre::Entity* e = targetEntity();
    if (!e) { report(failure(QStringLiteral("select a mesh first")), {}); return; }
    VertexBake::AoOptions o;
    o.samples = samples;
    o.distanceFraction = static_cast<float>(distancePct / 100.0);
    VertexBake::aoTargetFromId(target.toStdString(), &o.target);
    o.multiply = multiply;
    const OpResult r = bakeAo(e, o);
    report(r, QStringLiteral("Baked AO into %1 vertices").arg(r.details.value("verticesBaked").toInt()));
}

void VertexPaintController::bakeDirtMask(double strength, double threshold)
{
    Ogre::Entity* e = targetEntity();
    if (!e) { report(failure(QStringLiteral("select a mesh first")), {}); return; }
    VertexBake::DirtOptions o;
    o.strength = static_cast<float>(strength);
    o.threshold = static_cast<float>(threshold);
    o.colour = toOgre(paintColourNow());
    const OpResult r = bakeDirt(e, o);
    report(r, QStringLiteral("Dirtied %1 vertices").arg(r.details.value("verticesDirtied").toInt()));
}

void VertexPaintController::resetVertexAlpha()
{
    Ogre::Entity* e = targetEntity();
    if (!e) { report(failure(QStringLiteral("select a mesh first")), {}); return; }
    const OpResult r = resetAlpha(e);
    report(r, QStringLiteral("Alpha reset on %1 vertices").arg(r.details.value("verticesChanged").toInt()));
}

QStringList VertexPaintController::paletteNames() const
{
    QStringList out;
    for (const auto& p : ColorPaletteLibrary::allPalettes()) out << QString::fromStdString(p.name);
    return out;
}

// ============================================================== overlay

class VertexPaintController::OverlayState {
public:
    std::string nodeName, objName;
    Ogre::SceneNode* node = nullptr;
    Ogre::ManualObject* obj = nullptr;
    std::string entityName;
};

void VertexPaintController::clearOverlay()
{
    if (!m_overlay) return;
    Manager* mgr = Manager::getSingletonPtr();
    Ogre::SceneManager* scene = mgr ? mgr->getSceneMgr() : nullptr;
    if (scene) {
        Ogre::SceneNode* live = (m_overlay->node && scene->hasSceneNode(m_overlay->nodeName)) ? m_overlay->node : nullptr;
        if (m_overlay->obj && scene->hasManualObject(m_overlay->objName)) {
            if (live) live->detachObject(m_overlay->obj);
            scene->destroyManualObject(m_overlay->obj);
        }
        if (live) {
            if (auto* parent = live->getParentSceneNode()) parent->removeChild(live);
            scene->destroySceneNode(live);
        }
    }
    delete m_overlay;
    m_overlay = nullptr;
}

void VertexPaintController::refreshOverlay()
{
    clearOverlay();
    auto* edit = EditModeController::instance();
    Ogre::Entity* e = targetEntity();
    if (!e) return;
    const bool inEdit = edit && edit->isEditModeActive() && edit->editEntity() == e && edit->currentMesh();
    const bool haveWand = !inEdit && e->getName() == m_wandEntity && !m_wandFaces.empty();
    // Dots mark flat faces while editing (yellow); outside Edit Mode they also show the Magic Wand selection (cyan).
    if (!(inEdit && m_showOverlay) && !haveWand) return;
    Manager* mgr = Manager::getSingletonPtr();
    Ogre::SceneManager* scene = mgr ? mgr->getSceneMgr() : nullptr;
    Ogre::SceneNode* parent = e->getParentSceneNode();
    if (!scene || !parent) return;

    std::vector<EditableSubMesh> loaded;
    if (!inEdit) loaded = readSubMeshes(e);
    const auto& subs = inEdit ? edit->currentMesh()->subMeshes() : loaded;
    std::vector<std::pair<Ogre::Vector3, Ogre::ColourValue>> pts;
    size_t base = 0;
    for (const auto& sub : subs) {
        const size_t n = VertexShading::faceCount(sub);
        for (size_t f = 0; f < n; ++f) {
            if (inEdit && VertexShading::isFlatLike(VertexShading::modeOf(sub, f)))
                pts.emplace_back(VertexPaint::faceCentroid(sub, f), Ogre::ColourValue(1.0f, 0.85f, 0.2f, 1.0f));
            else if (haveWand && m_wandFaces.count(static_cast<int>(base + f)))
                pts.emplace_back(VertexPaint::faceCentroid(sub, f), Ogre::ColourValue(0.2f, 0.9f, 1.0f, 1.0f));
        }
        base += n;
    }
    if (pts.empty()) return;

    constexpr const char* kMat = "VertexPaint/FlatDot";
    auto& mm = Ogre::MaterialManager::getSingleton();
    Ogre::MaterialPtr mat = mm.getByName(kMat);
    if (!mat) {
        mat = mm.create(kMat, Ogre::ResourceGroupManager::INTERNAL_RESOURCE_GROUP_NAME);
        Ogre::Pass* pass = mat->getTechnique(0)->getPass(0);
        pass->setLightingEnabled(false);
        pass->setVertexColourTracking(Ogre::TVC_DIFFUSE);
        pass->setDepthCheckEnabled(true);
        pass->setDepthBias(2.0f);
        pass->setDepthWriteEnabled(false);
        pass->setPointSize(5.0f);
        pass->setPointSpritesEnabled(false);
    }
    m_overlay = new OverlayState();
    m_overlay->nodeName = "Unnamed_VertexPaintOverlay";
    m_overlay->objName = "VertexPaintFlatDots";
    if (scene->hasSceneNode(m_overlay->nodeName)) scene->destroySceneNode(m_overlay->nodeName);
    if (scene->hasManualObject(m_overlay->objName)) scene->destroyManualObject(m_overlay->objName);
    m_overlay->node = scene->createSceneNode(m_overlay->nodeName);
    parent->addChild(m_overlay->node);
    m_overlay->obj = scene->createManualObject(m_overlay->objName);
    m_overlay->obj->setRenderQueueGroup(Ogre::RENDER_QUEUE_OVERLAY);
    m_overlay->obj->setQueryFlags(0);
    m_overlay->obj->begin(kMat, Ogre::RenderOperation::OT_POINT_LIST);
    for (const auto& p : pts) {
        m_overlay->obj->position(p.first);
        m_overlay->obj->colour(p.second);
    }
    m_overlay->obj->end();
    m_overlay->node->attachObject(m_overlay->obj);
    m_overlay->entityName = e->getName();
}
