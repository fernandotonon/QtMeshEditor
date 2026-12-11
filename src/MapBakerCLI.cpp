/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#include "MapBakerCLI.h"

#include "CLIPipeline.h"
#include "EditableMesh.h"
#include "Manager.h"
#include "MeshImporterExporter.h"
#include "SentryReporter.h"

#include <OgreEntity.h>
#include <OgreSceneNode.h>

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <set>
#include <map>

namespace MapBakerCLI {

namespace {
struct ErrStream {
    QString buf;
    ErrStream& operator<<(const QString& t) { buf += t; flushLines(); return *this; }
    ErrStream& operator<<(const char* t) { buf += QString::fromUtf8(t); flushLines(); return *this; }
    void flush() { if (!buf.isEmpty()) { CLIPipeline::writeCliError(buf); buf.clear(); } }
    void flushLines() { if (buf.endsWith('\n')) flush(); }
};
ErrStream& err() { static ErrStream s; return s; }

void usage()
{
    err() << "Usage: qtmesh bake --low <low.fbx> --high <high.fbx> --maps <list> -o <dir>\n"
             "         [--resolution N] [--padding PX] [--cage D] [--ao-samples N] [--ao-distance D]\n"
             "         [--flat-normals] [--directx] [--prefix NAME] [--json]\n"
             "       qtmesh bake --list-maps\n"
             "  maps: " << MapBaker::allMapIds().join(',') << " (or 'all')\n"
             "  The LOW mesh needs UVs (run `qtmesh uv --unwrap` first).\n";
    err().flush();
}

} // namespace

Ogre::Entity* loadNewEntity(const QString& path, QString* error)
{
    const QFileInfo fi(path);
    if (!fi.exists()) { *error = QStringLiteral("file not found: %1").arg(path); return nullptr; }
    if (!CLIPipeline::initOgreHeadless()) { *error = QStringLiteral("could not initialise the renderer"); return nullptr; }
    std::set<Ogre::Entity*> before;
    for (Ogre::Entity* e : Manager::getSingleton()->getEntities())
        if (e && e->getMovableType() == "Entity") before.insert(e);
    MeshImporterExporter::importer({fi.absoluteFilePath()});
    for (Ogre::Entity* e : Manager::getSingleton()->getEntities())
        if (e && e->getMovableType() == "Entity" && !before.count(e) && e->getMesh()) return e;
    *error = QStringLiteral("failed to load %1").arg(path);
    return nullptr;
}

bool meshFromEntity(Ogre::Entity* entity, MapBaker::Mesh* out, QString* error)
{
    EditableMesh em;
    if (!entity || !em.loadFromEntity(entity)) { *error = QStringLiteral("could not read the mesh geometry"); return false; }
    Ogre::Matrix4 xf = Ogre::Matrix4::IDENTITY;
    if (entity->getParentSceneNode()) xf = entity->getParentSceneNode()->_getFullTransform();
    const Ogre::Matrix3 nrm = [&] { Ogre::Matrix3 m; xf.extract3x3Matrix(m); return m.Inverse().Transpose(); }();

    std::map<std::string, int> materialIds;
    for (const EditableSubMesh& sm : em.subMeshes()) {
        const uint32_t base = uint32_t(out->positions.size());
        for (const EditableVertex& v : sm.vertices) {
            out->positions.push_back(xf * v.position);
            Ogre::Vector3 n = v.hasNormal ? nrm * v.normal : Ogre::Vector3::ZERO;
            if (n.squaredLength() > 0) n.normalise();
            out->normals.push_back(n);
            out->uvs.push_back(v.hasUV ? v.uv : Ogre::Vector2::ZERO);
        }
        const int mat = materialIds.emplace(sm.materialName, int(materialIds.size())).first->second;
        for (const EditableTriangle& t : sm.triangles) {
            for (int k = 0; k < 3; ++k) out->indices.push_back(base + t.indices[k]);
            out->triMaterial.push_back(mat);
        }
    }
    // A mesh with any zero normal falls back to face normals everywhere (see normalAt).
    for (const Ogre::Vector3& n : out->normals)
        if (n.squaredLength() < 0.5f) { out->normals.clear(); break; }
    if (out->indices.empty()) { *error = QStringLiteral("the mesh has no triangles"); return false; }
    return true;
}

int run(int argc, char* argv[])
{
    QString lowPath, highPath, outDir, mapsArg, prefix;
    MapBaker::Options opt;
    bool json = false;
    for (int i = 1; i < argc; ++i) {
        const QString a(argv[i]);
        auto next = [&](QString* dst) { if (i + 1 < argc) { *dst = QString(argv[++i]); return true; } return false; };
        QString v;
        if (a == "bake" || a == "--cli") continue;
        if (a == "--list-maps") { for (const QString& id : MapBaker::allMapIds()) CLIPipeline::writeOutput(id + QLatin1Char('\n')); return 0; }
        if (a == "--low") { next(&lowPath); continue; }
        if (a == "--high") { next(&highPath); continue; }
        if (a == "--maps") { next(&mapsArg); continue; }
        if (a == "-o" || a == "--output") { next(&outDir); continue; }
        if (a == "--prefix") { next(&prefix); continue; }
        if (a == "--resolution" && next(&v)) { opt.resolution = v.toInt(); continue; }
        if (a == "--padding" && next(&v)) { opt.paddingPixels = v.toInt(); continue; }
        if (a == "--cage" && next(&v)) { opt.cageDistance = v.toFloat(); continue; }
        if (a == "--ao-samples" && next(&v)) { opt.aoSamples = v.toInt(); continue; }
        if (a == "--ao-distance" && next(&v)) { opt.aoDistance = v.toFloat(); continue; }
        if (a == "--flat-normals") { opt.averageNormals = false; continue; }
        if (a == "--directx") { opt.flipGreen = true; continue; }
        if (a == "--json") { json = true; continue; }
    }
    if (lowPath.isEmpty() || highPath.isEmpty() || outDir.isEmpty() || mapsArg.isEmpty()) { usage(); return 2; }

    std::vector<MapBaker::MapType> maps;
    if (mapsArg.trimmed().toLower() == QLatin1String("all")) {
        for (const QString& id : MapBaker::allMapIds()) { MapBaker::MapType t; MapBaker::mapFromId(id, &t); maps.push_back(t); }
    } else {
        for (const QString& id : mapsArg.split(',', Qt::SkipEmptyParts)) {
            MapBaker::MapType t;
            if (!MapBaker::mapFromId(id, &t)) {
                err() << "Unknown map '" << id << "'. Try --list-maps.\n"; err().flush(); return 1;
            }
            maps.push_back(t);
        }
    }

    QString error;
    Ogre::Entity* lowE = loadNewEntity(lowPath, &error);
    if (!lowE) { err() << error << "\n"; err().flush(); return 1; }
    MapBaker::Mesh low;
    if (!meshFromEntity(lowE, &low, &error)) { err() << "low: " << error << "\n"; err().flush(); return 1; }
    Ogre::Entity* highE = loadNewEntity(highPath, &error);
    if (!highE) { err() << error << "\n"; err().flush(); return 1; }
    MapBaker::Mesh high;
    if (!meshFromEntity(highE, &high, &error)) { err() << "high: " << error << "\n"; err().flush(); return 1; }

    SentryReporter::addBreadcrumb("mesh.bake.start", QStringLiteral("maps=%1 res=%2").arg(maps.size()).arg(opt.resolution));
    const MapBaker::Result r = MapBaker::bake(low, high, maps, opt);
    if (!r.ok()) { err() << "bake failed: " << r.error << "\n"; err().flush(); return 1; }

    if (!QDir().mkpath(outDir)) { err() << "cannot create " << outDir << "\n"; err().flush(); return 1; }
    const QString stem = prefix.isEmpty() ? QFileInfo(lowPath).completeBaseName() : prefix;
    QJsonArray written;
    for (const auto& kv : r.maps) {
        const QString path = QDir(outDir).filePath(QStringLiteral("%1_%2.png").arg(stem, MapBaker::mapId(kv.first)));
        if (!kv.second.save(path)) { err() << "cannot write " << path << "\n"; err().flush(); return 1; }
        written.append(path);
    }
    SentryReporter::addBreadcrumb("mesh.bake.done", QStringLiteral("written=%1 hit=%2/%3").arg(r.maps.size()).arg(r.texelsHit).arg(r.texelsCovered));

    if (json) {
        QJsonObject o;
        o["written"] = written;
        o["resolution"] = opt.resolution;
        o["texelsCovered"] = r.texelsCovered;
        o["texelsHit"] = r.texelsHit;
        o["cageDistance"] = double(r.cageDistance);
        CLIPipeline::writeOutput(QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Indented)));
    } else {
        CLIPipeline::writeOutput(QStringLiteral("Baked %1 map(s) into %2 (%3/%4 texels reached the high mesh, cage %5)\n")
                                     .arg(r.maps.size()).arg(outDir).arg(r.texelsHit).arg(r.texelsCovered).arg(double(r.cageDistance), 0, 'g', 4));
        for (const auto& w : written) CLIPipeline::writeOutput(QStringLiteral("  %1\n").arg(w.toString()));
    }
    return r.texelsHit > 0 ? 0 : 1; // a bake that never touched the high mesh is a failure, not a success
}

} // namespace MapBakerCLI
