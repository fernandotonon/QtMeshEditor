/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#include "PhysicsCLI.h"

#include "CLIPipeline.h"
#include "MapBakerCLI.h"
#include "Manager.h"
#include "MeshImporterExporter.h"
#include "PhysicsScene.h"
#include "SceneOps.h"
#include "SentryReporter.h"
#include "VATBaker.h"
#include "VertexPaintCLI.h"

#include <OgreEntity.h>
#include <OgreSceneNode.h>

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>

namespace PhysicsCLI {

namespace {

void usage()
{
    CLIPipeline::writeCliError(QStringLiteral(
        "Usage: qtmesh sim <file> --mode rigid|ragdoll|cloth [--frames 120] [--fps 30] [--substeps 8] [--clip NAME]\n"
        "                 [--gravity x,y,z] -o <out>\n"
        "  rigid:   [--entities a,b] [--static ground,floor] [--shape box|sphere|capsule|hull] [--ground [height]]\n"
        "           -> node-animation clip; -o scene.glb\n"
        "  ragdoll: [--entity NAME] [--ground-height H] [--ground-angle DEG] [--total-mass KG] [--limit-scale S]\n"
        "           -> skeletal clip on the rig; -o rig.glb\n"
        "  cloth:   [--entity NAME] [--pin 0,1,5-8 | --pin-top 0.02] [--sphere cx,cy,cz,r]... [--ground H] [--wind x,y,z]\n"
        "           [--stretch-compliance C] [--bend-compliance C] [--self-collision [--self-distance D]]\n"
        "           -o <dir>  (--bake vat, the default: OpenVAT mesh-anim texture set)\n"));
}

QJsonArray vec(const QString& text)
{
    QJsonArray a;
    for (const QString& p : text.split(',')) a.append(p.trimmed().toDouble());
    return a;
}

bool loadInput(const QString& path, QString* error)
{
    const QFileInfo fi(path);
    if (!fi.exists()) { *error = QStringLiteral("file not found: %1").arg(path); return false; }
    if (!CLIPipeline::initOgreHeadless()) { *error = QStringLiteral("could not initialise the renderer"); return false; }
    const QString l = path.toLower();
    if (l.endsWith(".glb") || l.endsWith(".gltf")) {
        if (!MeshImporterExporter::sceneImporter(fi.absoluteFilePath())) { *error = QStringLiteral("failed to import %1").arg(path); return false; }
        return true;
    }
    MeshImporterExporter::importer({fi.absoluteFilePath()});
    return true;
}

} // namespace

int run(int argc, char* argv[])
{
    QString in, out, bake = QStringLiteral("auto");
    QJsonObject spec;
    QJsonArray colliders;
    for (int i = 1; i < argc; ++i) {
        const QString a(argv[i]);
        auto val = [&](QString* d) { if (i + 1 < argc) { *d = QString(argv[++i]); return true; } return false; };
        QString v;
        if (a == "sim" || a == "--cli") continue;
        if (a == "-o" || a == "--output") { val(&out); continue; }
        if (a == "--bake" && val(&v)) { bake = v.toLower(); continue; }
        if (a == "--mode" && val(&v)) { spec["mode"] = v; continue; }
        if (a == "--frames" && val(&v)) { spec["frames"] = v.toInt(); continue; }
        if (a == "--fps" && val(&v)) { spec["fps"] = v.toDouble(); continue; }
        if (a == "--substeps" && val(&v)) { spec["substeps"] = v.toInt(); continue; }
        if (a == "--clip" && val(&v)) { spec["clip"] = v; continue; }
        if (a == "--gravity" && val(&v)) { spec["gravity"] = vec(v); continue; }
        if (a == "--wind" && val(&v)) { spec["wind"] = vec(v); continue; }
        if ((a == "--entities" || a == "--static") && val(&v)) { QJsonArray l; for (const QString& p : v.split(',')) l.append(p.trimmed()); spec[a.mid(2)] = l; continue; }
        if (a == "--shape" && val(&v)) { spec["shape"] = v; continue; }
        if (a == "--entity" && val(&v)) { spec["entity"] = v; continue; }
        if (a == "--ground") { // optional numeric height
            if (i + 1 < argc && !QString(argv[i + 1]).startsWith(QLatin1String("--"))) {   // "0" and "-1.5" are valid heights
                bool ok = false; const double h = QString(argv[i + 1]).toDouble(&ok);
                if (ok) { spec["ground"] = h; ++i; continue; }
            }
            spec["ground"] = true; continue;
        }
        if (a == "--ground-height" && val(&v)) { spec["ground_height"] = v.toDouble(); continue; }
        if (a == "--ground-angle" && val(&v)) { spec["ground_angle"] = v.toDouble(); continue; }
        if (a == "--total-mass" && val(&v)) { spec["total_mass"] = v.toDouble(); continue; }
        if (a == "--limit-scale" && val(&v)) { spec["limit_scale"] = v.toDouble(); continue; }
        if (a == "--mass" && val(&v)) { spec["mass"] = v.toDouble(); continue; }
        if (a == "--friction" && val(&v)) { spec["friction"] = v.toDouble(); continue; }
        if (a == "--restitution" && val(&v)) { spec["restitution"] = v.toDouble(); continue; }
        if (a == "--pin" && val(&v)) {
            std::vector<int> l;
            if (!VertexPaintCLI::parseFaceList(v, &l)) { CLIPipeline::writeCliError(QStringLiteral("Error: bad --pin list '%1'\n").arg(v)); return 2; }
            QJsonArray arr; for (int x : l) arr.append(x); spec["pin"] = arr; continue;
        }
        if (a == "--pin-top" && val(&v)) { spec["pin_top"] = v.toDouble(); continue; }
        if (a == "--stretch-compliance" && val(&v)) { spec["stretch_compliance"] = v.toDouble(); continue; }
        if (a == "--bend-compliance" && val(&v)) { spec["bend_compliance"] = v.toDouble(); continue; }
        if (a == "--self-collision") { spec["self_collision"] = true; continue; }
        if (a == "--self-distance" && val(&v)) { spec["self_distance"] = v.toDouble(); continue; }
        if (a == "--sphere" && val(&v)) {
            const QJsonArray n = vec(v);
            if (n.size() != 4) { CLIPipeline::writeCliError(QStringLiteral("Error: --sphere needs cx,cy,cz,r\n")); return 2; }
            colliders.append(QJsonObject{{"type", "sphere"}, {"center", QJsonArray{n[0], n[1], n[2]}}, {"radius", n[3]}});
            continue;
        }
        if (!a.startsWith('-') && in.isEmpty()) { in = a; continue; }
    }
    if (!colliders.isEmpty()) spec["colliders"] = colliders;
    if (in.isEmpty() || out.isEmpty() || !spec.contains("mode")) { usage(); return 2; }

    QString err;
    if (!loadInput(in, &err)) { CLIPipeline::writeCliError(err + "\n"); return 1; }
    SentryReporter::addBreadcrumb("sim.cli", spec.value("mode").toString());
    const PhysicsScene::Outcome r = PhysicsScene::run(spec);
    if (!r.ok) { CLIPipeline::writeCliError(QStringLiteral("Error: %1\n").arg(r.error)); return 1; }

    const QString mode = spec.value("mode").toString();
    const bool vat = mode == "cloth" && (bake == "auto" || bake == "vat");
    if (vat) {
        const QString clip = r.info.value("clip").toString();
        Ogre::Entity* e = SceneOps::findEntity(spec.value("entity").toString().toStdString());
        if (!e) for (Ogre::Entity* c : Manager::getSingleton()->getEntities()) if (c && c->getMovableType() == "Entity") { e = c; break; }
        VATBaker::Options o;
        o.mode = VATBaker::Mode::MeshAnim;
        o.animationName = clip;
        o.fps = spec.value("fps").toDouble(30.0);
        o.outputDir = QFileInfo(out).absoluteFilePath();
        QDir().mkpath(o.outputDir);
        const VATBaker::BakeResult b = VATBaker::bake(e, o);
        if (!b.ok) { CLIPipeline::writeCliError(QStringLiteral("Error: VAT bake failed: %1\n").arg(b.error)); return 1; }
        CLIPipeline::writeOutput(QStringLiteral("cloth baked: %1 frames x %2 vertices -> %3\n").arg(b.frameCount).arg(b.vertexCount).arg(b.posTexPath));
        return 0;
    }
    // rigid -> scene export (node clips), ragdoll / cloth-as-mesh -> entity export.
    int rc = -1;
    if (mode == "rigid") rc = MeshImporterExporter::sceneExporter(QFileInfo(out).absoluteFilePath());
    else {
        Ogre::Entity* e = SceneOps::findEntity(spec.value("entity").toString().toStdString());
        if (!e) for (Ogre::Entity* c : Manager::getSingleton()->getEntities()) if (c && c->getMovableType() == "Entity") { e = c; break; }
        if (e && e->getParentSceneNode())
            rc = MeshImporterExporter::exporter(e->getParentSceneNode(), QFileInfo(out).absoluteFilePath(), CLIPipeline::formatForExtension(out));
    }
    if (rc != 0) { CLIPipeline::writeCliError(QStringLiteral("Error: export to %1 failed\n").arg(out)); return 1; }
    CLIPipeline::writeOutput(QStringLiteral("%1 baked (%2 frames, clip '%3') -> %4\n").arg(mode).arg(r.info.value("frames").toInt()).arg(r.info.value("clip").toString(), out));
    return 0;
}

} // namespace PhysicsCLI
