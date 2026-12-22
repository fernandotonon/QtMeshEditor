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
#include "SceneOps.h"
#include "MinimalEXRWriter.h"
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
             "         [--flat-normals] [--directx] [--tangents mikk|uv] [--prefix NAME] [--format png|exr] [--json]\n"
             "       qtmesh bake --scene scene.glb --maps <list> -o <dir>   (bakes every <name>_low / <name>_high pair)\n"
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

std::vector<Ogre::Entity*> loadNewEntities(const QString& path, QString* error)
{
    std::vector<Ogre::Entity*> out;
    const QFileInfo fi(path);
    if (!fi.exists()) { *error = QStringLiteral("file not found: %1").arg(path); return out; }
    if (!CLIPipeline::initOgreHeadless()) { *error = QStringLiteral("could not initialise the renderer"); return out; }
    std::set<Ogre::Entity*> before;
    for (Ogre::Entity* e : Manager::getSingleton()->getEntities())
        if (e && e->getMovableType() == "Entity") before.insert(e);
    MeshImporterExporter::importer({fi.absoluteFilePath()});
    for (Ogre::Entity* e : Manager::getSingleton()->getEntities())
        if (e && e->getMovableType() == "Entity" && !before.count(e) && e->getMesh()) out.push_back(e);
    if (out.empty()) *error = QStringLiteral("failed to load %1").arg(path);
    return out;
}

bool formatFromId(const QString& id, Format* out)
{
    const QString k = id.trimmed().toLower();
    if (k == QLatin1String("png")) { *out = Format::Png; return true; }
    if (k == QLatin1String("exr")) { *out = Format::Exr; return true; }
    return false;
}

bool writeMaps(const MapBaker::Result& result, const QString& dir, const QString& stem, Format format,
               QStringList* written, QString* error)
{
    // The stem is joined into an output path: a name carrying a separator or ".." must never leave `dir`.
    if (stem.isEmpty() || stem.contains(QLatin1Char('/')) || stem.contains(QLatin1Char('\\')) || stem.contains(QLatin1String("..")))
        { *error = QStringLiteral("invalid output name '%1'").arg(stem); return false; }
    if (!QDir().mkpath(dir)) { *error = QStringLiteral("cannot create %1").arg(dir); return false; }
    for (const auto& kv : result.maps) {
        const QString ext = format == Format::Exr ? QStringLiteral("exr") : QStringLiteral("png");
        const QString path = QDir(dir).filePath(QStringLiteral("%1_%2.%3").arg(stem, MapBaker::mapId(kv.first), ext));
        bool ok;
        if (format == Format::Exr) {
            const int n = kv.second.width();
            std::vector<float> rgba;
            const auto it = result.floatMaps.find(kv.first);
            if (it != result.floatMaps.end()) {
                rgba = it->second;
            } else {
                rgba.reserve(size_t(n) * size_t(kv.second.height()) * 4);
                for (int y = 0; y < kv.second.height(); ++y) {
                    const uchar* row = kv.second.constScanLine(y);
                    for (int i = 0; i < n * 4; ++i) rgba.push_back(row[i] / 255.0f);
                }
            }
            ok = MinimalEXR::writeRGBA32F(path, n, kv.second.height(), rgba);
        } else {
            ok = kv.second.save(path);
        }
        if (!ok) { *error = QStringLiteral("cannot write %1").arg(path); return false; }
        written->append(path);
    }
    return true;
}

GroupBakeResult bakeGroups(const std::vector<Ogre::Entity*>& entities, const std::vector<MapBaker::MapType>& maps,
                           const MapBaker::Options& options, const QString& dir, Format format)
{
    GroupBakeResult out;
    // A bakeable object = a whole entity or one submesh of an entity.
    struct Part { Ogre::Entity* entity; int submesh; };
    std::vector<Part> parts;
    MapBaker::NamePairing pairing;
    auto tryNames = [&](const std::vector<Part>& cand, const std::vector<QString>& names) {
        if (!pairing.groups.empty()) return;
        MapBaker::NamePairing p = MapBaker::pairByName(names);
        if (!p.groups.empty()) { pairing = std::move(p); parts = cand; }
        else if (pairing.unpaired.isEmpty()) pairing.unpaired = p.unpaired;
    };
    {
        std::vector<Part> cand;
        std::vector<QString> byEntity, byNode;
        for (Ogre::Entity* e : entities) {
            cand.push_back({e, -1});
            byEntity.push_back(QString::fromStdString(e->getName()));
            const Ogre::SceneNode* n = e->getParentSceneNode();
            byNode.push_back(QString::fromStdString(n ? n->getName() : e->getName()));
        }
        tryNames(cand, byEntity);
        tryNames(cand, byNode);
    }
    if (pairing.groups.empty()) {
        std::vector<Part> cand;
        std::vector<QString> bySub;
        for (Ogre::Entity* e : entities) {
            SceneOps::SubMeshSet set;
            if (!SceneOps::readSet(e, set)) continue;
            for (size_t i = 0; i < set.names.size(); ++i) { cand.push_back({e, int(i)}); bySub.push_back(set.names[i]); }
        }
        tryNames(cand, bySub);
    }
    out.unpaired = pairing.unpaired;
    if (pairing.groups.empty()) {
        out.error = QStringLiteral("no `<name>_low` / `<name>_high` pair found among %1 object(s) (checked entity, node and submesh names)").arg(entities.size());
        return out;
    }
    MapBaker::Options opt = options;
    opt.keepFloat = format == Format::Exr;
    for (const MapBaker::NameGroup& g : pairing.groups) {
        GroupBake gb;
        gb.base = g.base;
        gb.lowObjects = int(g.low.size());
        gb.highObjects = int(g.high.size());
        MapBaker::Mesh low, high;
        QString err;
        auto gather = [&](const std::vector<int>& idx, MapBaker::Mesh* dst) {
            for (int i : idx) {
                MapBaker::Mesh m;
                if (!meshFromEntity(parts[size_t(i)].entity, &m, &err, parts[size_t(i)].submesh)) return false;
                MapBaker::appendMesh(*dst, m);
            }
            return true;
        };
        if (!gather(g.low, &low) || !gather(g.high, &high)) { gb.error = err; out.groups.push_back(gb); continue; }
        const MapBaker::Result r = MapBaker::bake(low, high, maps, opt);
        if (!r.ok()) { gb.error = r.error; out.groups.push_back(gb); continue; }
        gb.texelsCovered = r.texelsCovered;
        gb.texelsHit = r.texelsHit;
        if (r.texelsHit == 0) { gb.error = QStringLiteral("no ray reached the high mesh (nothing written)"); out.groups.push_back(gb); continue; }
        if (!writeMaps(r, dir, g.base, format, &gb.written, &err)) gb.error = err;
        out.groups.push_back(gb);
    }
    return out;
}

bool meshFromEntity(Ogre::Entity* entity, MapBaker::Mesh* out, QString* error, int onlySubmesh)
{
    EditableMesh em;
    if (!entity || !em.loadFromEntity(entity)) { *error = QStringLiteral("could not read the mesh geometry"); return false; }
    Ogre::Matrix4 xf = Ogre::Matrix4::IDENTITY;
    if (entity->getParentSceneNode()) xf = entity->getParentSceneNode()->_getFullTransform();
    const Ogre::Matrix3 nrm = [&] { Ogre::Matrix3 m; xf.extract3x3Matrix(m); return m.Inverse().Transpose(); }();

    std::map<std::string, int> materialIds;
    if (onlySubmesh >= int(em.subMeshes().size())) { *error = QStringLiteral("submesh index out of range"); return false; }
    int smIndex = -1;
    for (const EditableSubMesh& sm : em.subMeshes()) {
        if (onlySubmesh >= 0 && ++smIndex != onlySubmesh) continue;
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
    QString lowPath, highPath, outDir, mapsArg, prefix, scenePath, formatArg = QStringLiteral("png");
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
        if (a == "--scene") { next(&scenePath); continue; }
        if (a == "--format") { next(&formatArg); continue; }
        if (a == "-o" || a == "--output") { next(&outDir); continue; }
        if (a == "--prefix") { next(&prefix); continue; }
        if (a == "--resolution" && next(&v)) { opt.resolution = v.toInt(); continue; }
        if (a == "--padding" && next(&v)) { opt.paddingPixels = v.toInt(); continue; }
        if (a == "--cage" && next(&v)) { opt.cageDistance = v.toFloat(); continue; }
        if (a == "--ao-samples" && next(&v)) { opt.aoSamples = v.toInt(); continue; }
        if (a == "--ao-distance" && next(&v)) { opt.aoDistance = v.toFloat(); continue; }
        if (a == "--flat-normals") { opt.averageNormals = false; continue; }
        if (a == "--directx") { opt.flipGreen = true; continue; }
        if (a == "--tangents" && next(&v)) {
            const QString k = v.trimmed().toLower();
            if (k == "mikk" || k == "mikktspace") opt.tangents = MapBaker::TangentBasis::Mikk;
            else if (k == "uv") opt.tangents = MapBaker::TangentBasis::Uv;
            else { err() << "Error: --tangents must be mikk or uv\n"; return 2; }
            continue;
        }
        if (a == "--json") { json = true; continue; }
    }
    const bool grouped = !scenePath.isEmpty();
    if (outDir.isEmpty() || mapsArg.isEmpty() || (!grouped && (lowPath.isEmpty() || highPath.isEmpty()))) { usage(); return 2; }
    Format format;
    if (!formatFromId(formatArg, &format)) { err() << "Unknown --format '" << formatArg << "' (png or exr)\n"; err().flush(); return 2; }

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
    if (grouped) {
        const std::vector<Ogre::Entity*> ents = loadNewEntities(scenePath, &error);
        if (ents.empty()) { err() << error << "\n"; err().flush(); return 1; }
        SentryReporter::addBreadcrumb("mesh.bake.start", QStringLiteral("groups maps=%1 res=%2").arg(maps.size()).arg(opt.resolution));
        const GroupBakeResult gr = bakeGroups(ents, maps, opt, outDir, format);
        if (!gr.error.isEmpty()) { err() << gr.error << "\n"; err().flush(); return 1; }
        int failed = 0, anyHit = 0;
        QJsonArray groups;
        for (const GroupBake& g : gr.groups) {
            if (!g.ok()) ++failed;
            if (g.texelsHit > 0) ++anyHit;
            QJsonArray w;
            for (const QString& p : g.written) w.append(p);
            groups.append(QJsonObject{{"base", g.base}, {"written", w}, {"texelsCovered", g.texelsCovered},
                                      {"texelsHit", g.texelsHit}, {"error", g.error}});
            if (!json)
                CLIPipeline::writeOutput(g.ok() ? QStringLiteral("%1: %2 map(s), %3/%4 texels reached the high mesh\n")
                                                      .arg(g.base).arg(g.written.size()).arg(g.texelsHit).arg(g.texelsCovered)
                                                : QStringLiteral("%1: FAILED - %2\n").arg(g.base, g.error));
        }
        for (const QString& u : gr.unpaired) err() << "warning: unpaired " << u << "\n";
        err().flush();
        if (json) CLIPipeline::writeOutput(QString::fromUtf8(QJsonDocument(QJsonObject{{"groups", groups},
                {"unpaired", QJsonArray::fromStringList(gr.unpaired)}}).toJson(QJsonDocument::Indented)));
        return (failed == 0 && anyHit > 0) ? 0 : 1;
    }
    opt.keepFloat = format == Format::Exr;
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

    if (r.texelsHit == 0) { err() << "bake failed: no ray reached the high mesh (nothing written)\n"; err().flush(); return 1; }
    const QString stem = prefix.isEmpty() ? QFileInfo(lowPath).completeBaseName() : prefix;
    QStringList writtenList;
    if (!writeMaps(r, outDir, stem, format, &writtenList, &error)) { err() << error << "\n"; err().flush(); return 1; }
    QJsonArray written = QJsonArray::fromStringList(writtenList);
    SentryReporter::addBreadcrumb("mesh.bake.done", QStringLiteral("written=%1 hit=%2/%3").arg(r.maps.size()).arg(r.texelsHit).arg(r.texelsCovered));

    if (json) {
        QJsonObject o;
        o["written"] = written;
        o["resolution"] = opt.resolution;
        o["texelsCovered"] = r.texelsCovered;
        o["texelsHit"] = r.texelsHit;
        o["cageDistance"] = double(r.cageDistance);
        o["tangents"] = r.tangentsUsed == MapBaker::TangentBasis::Mikk ? "mikktspace" : "uv";
        CLIPipeline::writeOutput(QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Indented)));
    } else {
        CLIPipeline::writeOutput(QStringLiteral("Baked %1 map(s) into %2 (%3/%4 texels reached the high mesh, cage %5)\n")
                                     .arg(r.maps.size()).arg(outDir).arg(r.texelsHit).arg(r.texelsCovered).arg(double(r.cageDistance), 0, 'g', 4));
        for (const auto& w : written) CLIPipeline::writeOutput(QStringLiteral("  %1\n").arg(w.toString()));
    }
    return r.texelsHit > 0 ? 0 : 1; // a bake that never touched the high mesh is a failure, not a success
}

} // namespace MapBakerCLI
