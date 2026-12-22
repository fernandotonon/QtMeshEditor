/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#include "ScanBake.h"

#include "MapBaker.h"
#include "MapBakerCLI.h"
#include "SentryReporter.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QMap>

#include <algorithm>

namespace ScanBake {

QString validate(const Settings& s)
{
    for (const QString& m : s.maps) {
        if (m.trimmed().compare(QLatin1String("all"), Qt::CaseInsensitive) == 0) continue;   // expanded in planPairs
        MapBaker::MapType t;
        if (!MapBaker::mapFromId(m, &t)) return QStringLiteral("unknown bake map '%1' (try: %2)").arg(m, MapBaker::allMapIds().join(','));
    }
    MapBakerCLI::Format f;
    if (!MapBakerCLI::formatFromId(s.format, &f)) return QStringLiteral("unknown bake format '%1' (png or exr)").arg(s.format);
    const QString t = s.tangents.trimmed().toLower();
    if (t != QLatin1String("mikk") && t != QLatin1String("uv")) return QStringLiteral("bake tangents must be mikk or uv");
    if (s.resolution < 16 || s.resolution > 8192) return QStringLiteral("bake resolution must be 16..8192");
    return {};
}

namespace {
QStringList expandMaps(const QStringList& ids)
{
    QStringList out;
    for (const QString& raw : ids) {
        const QString k = raw.trimmed().toLower();
        if (k == QLatin1String("all")) { for (const QString& m : MapBaker::allMapIds()) if (!out.contains(m)) out << m; }
        else if (!k.isEmpty() && !out.contains(k)) out << k;
    }
    return out;
}
} // namespace

Plan planPairs(const QStringList& files, const Settings& s)
{
    Plan plan;
    const QStringList maps = expandMaps(s.maps);
    const QString ext = s.format.trimmed().toLower() == QLatin1String("exr") ? QStringLiteral("exr") : QStringLiteral("png");

    QMap<QString, QStringList> byDir; // sorted -> deterministic
    for (const QString& f : files) byDir[QFileInfo(f).absolutePath()].append(QFileInfo(f).absoluteFilePath());

    for (auto it = byDir.constBegin(); it != byDir.constEnd(); ++it) {
        QStringList names = it.value();
        std::sort(names.begin(), names.end());
        std::vector<QString> stems;
        for (const QString& f : names) stems.push_back(QFileInfo(f).completeBaseName());
        const MapBaker::NamePairing pairing = MapBaker::pairByName(stems);
        for (const QString& u : pairing.unpaired) plan.unpaired << QStringLiteral("%1/%2").arg(it.key(), u);
        for (const MapBaker::NameGroup& g : pairing.groups) {
            Pair p;
            p.base = g.base;
            // A shared output folder must not let two same-named pairs from different source folders overwrite each other.
            QString outDir = s.outputDir.isEmpty() ? it.key() : QDir(s.outputDir).absolutePath();
            if (!s.outputDir.isEmpty() && byDir.size() > 1)
                outDir = QDir(outDir).filePath(QStringLiteral("%1_%2").arg(QFileInfo(it.key()).fileName())
                                                   .arg(qHash(it.key()) & 0xffffff, 6, 16, QLatin1Char('0')));
            p.outDir = outDir;
            qint64 newest = 0;
            for (int i : g.low) { p.lowFiles << names[size_t(i)]; newest = std::max(newest, QFileInfo(names[size_t(i)]).lastModified().toMSecsSinceEpoch()); }
            for (int i : g.high) { p.highFiles << names[size_t(i)]; newest = std::max(newest, QFileInfo(names[size_t(i)]).lastModified().toMSecsSinceEpoch()); }
            for (const QString& m : maps) {
                const QFileInfo out(QDir(p.outDir).filePath(QStringLiteral("%1_%2.%3").arg(p.base, m, ext)));
                if (!out.exists() || out.lastModified().toMSecsSinceEpoch() < newest) p.stale << m;
            }
            plan.pairs.push_back(p);
        }
    }
    return plan;
}

namespace {
bool readMesh(const QStringList& files, const std::function<void()>& clearScene, MapBaker::Mesh* dst, QString* error)
{
    for (const QString& f : files) {
        const std::vector<Ogre::Entity*> ents = MapBakerCLI::loadNewEntities(f, error);
        if (ents.empty()) return false;
        for (Ogre::Entity* e : ents) {
            MapBaker::Mesh m;
            if (!MapBakerCLI::meshFromEntity(e, &m, error)) { if (clearScene) clearScene(); return false; }
            MapBaker::appendMesh(*dst, m);
        }
        if (clearScene) clearScene();
    }
    return true;
}
} // namespace

Outcome bakePair(const Pair& pair, const Settings& s, const std::function<void()>& clearScene)
{
    Outcome out;
    MapBakerCLI::Format fmt;
    if (!MapBakerCLI::formatFromId(s.format, &fmt)) { out.error = QStringLiteral("unknown bake format '%1'").arg(s.format); return out; }
    std::vector<MapBaker::MapType> maps;
    for (const QString& id : pair.stale) {
        MapBaker::MapType t;
        if (MapBaker::mapFromId(id, &t)) maps.push_back(t);
    }
    if (maps.empty()) return out;

    SentryReporter::addBreadcrumb("mesh.bake.scan", QStringLiteral("%1 maps=%2").arg(pair.base).arg(maps.size()));
    MapBaker::Mesh low, high;
    if (!readMesh(pair.lowFiles, clearScene, &low, &out.error)) return out;
    if (!readMesh(pair.highFiles, clearScene, &high, &out.error)) return out;

    MapBaker::Options opt;
    opt.resolution = s.resolution;
    opt.keepFloat = fmt == MapBakerCLI::Format::Exr;
    opt.tangents = s.tangents.trimmed().toLower() == QLatin1String("uv") ? MapBaker::TangentBasis::Uv : MapBaker::TangentBasis::Mikk;
    const MapBaker::Result r = MapBaker::bake(low, high, maps, opt);
    if (!r.ok()) { out.error = r.error; return out; }
    out.texelsCovered = r.texelsCovered;
    out.texelsHit = r.texelsHit;
    if (r.texelsHit <= 0) { out.error = QStringLiteral("no ray reached the high-poly mesh (check that low and high overlap and the low mesh has UVs)"); return out; }
    MapBakerCLI::writeMaps(r, pair.outDir, pair.base, fmt, &out.written, &out.error);
    return out;
}

} // namespace ScanBake
