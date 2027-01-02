/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#include "ModelingCLI.h"

#include "CLIPipeline.h"
#include "MapBakerCLI.h"
#include "MeshImporterExporter.h"
#include "ModelingScene.h"
#include "SentryReporter.h"
#include "VertexPaintCLI.h"

#include <OgreEntity.h>
#include <OgreSceneNode.h>

#include <QFileInfo>
#include <QJsonArray>

namespace ModelingCLI {

namespace {
void usage()
{
    CLIPipeline::writeCliError(QStringLiteral(
        "Usage: qtmesh modeling <file> --op <op> [--submesh N|all] -o <out>\n"
        "  --op inset       --faces 0,1,4-6 [--thickness 0.1] [--depth 0] [--individual]\n"
        "  --op bridge      --loop-a 0,1,2,3 --loop-b 4,5,6,7 [--segments 1] [--open]\n"
        "  --op solidify    [--thickness 0.05]   (0 = auto)\n"
        "  --op symmetrize  [--axis x|y|z] [--keep positive|negative] [--offset 0]\n"
        "  --op bisect      [--normal x,y,z | --axis x|y|z] [--offset 0] [--keep positive|negative] [--no-fill]\n"
        "                   (cut at the plane normal.p = offset, keep one side; the cut is capped unless --no-fill)\n"
        "  --op proportional_move --vertices 3,4 --delta 0,0.5,0 [--radius 1] [--falloff smooth|sphere|linear|sharp]\n"
        "                         [--connected-only] [--mirror-axis x|y|z]\n"
        "  --op weighted_normals [--weight area|angle|area_angle]      --op auto_smooth [--angle 30] [--weight ...]\n"
        "  --op sculpt --mode grab|smooth|inflate|pinch|flatten|crease --point x,y,z [--point ...] [--radius R] [--strength S]\n"
        "              [--falloff F] [--delta x,y,z (grab)] [--mirror-axis x|y|z]\n"
        "  --op voxel_remesh [--resolution 96]   (one closed manifold surface; drops UVs - re-run `qtmesh uv --unwrap`)\n"
        "  --submesh all applies weighted_normals / auto_smooth to every submesh (other ops take a numeric index).\n"
        "  Face / vertex indices are local to the submesh. The mesh must be static (not skinned), except for proportional_move.\n"));
}

QJsonArray toArray(const std::vector<int>& v) { QJsonArray a; for (int i : v) a.append(i); return a; }
} // namespace

int run(int argc, char* argv[])
{
    QString in, out;
    QJsonObject spec;
    for (int i = 1; i < argc; ++i) {
        const QString a(argv[i]);
        auto val = [&](QString* d) { if (i + 1 < argc) { *d = QString(argv[++i]); return true; } return false; };
        QString v;
        if (a == "modeling" || a == "--cli") continue;
        if (a == "-o" || a == "--output") { val(&out); continue; }
        if (a == "--op" && val(&v)) { spec["op"] = v; continue; }
        if (a == "--submesh" && val(&v)) {
            if (v == "all") spec["submesh"] = v; else spec["submesh"] = v.toInt();
            continue;
        }
        if ((a == "--faces" || a == "--loop-a" || a == "--loop-b" || a == "--vertices") && val(&v)) {
            std::vector<int> list;
            if (!VertexPaintCLI::parseFaceList(v, &list)) { CLIPipeline::writeCliError(QStringLiteral("Error: bad index list '%1'\n").arg(v)); return 2; }
            spec[a == "--faces" ? "faces" : a == "--loop-a" ? "loop_a" : a == "--loop-b" ? "loop_b" : "vertices"] = toArray(list);
            continue;
        }
        if (a == "--thickness" && val(&v)) { spec["thickness"] = v.toDouble(); continue; }
        if (a == "--depth" && val(&v)) { spec["depth"] = v.toDouble(); continue; }
        if (a == "--radius" && val(&v)) { spec["radius"] = v.toDouble(); continue; }
        if (a == "--offset" && val(&v)) { spec["offset"] = v.toDouble(); continue; }
        if (a == "--segments" && val(&v)) { spec["segments"] = v.toInt(); continue; }
        if (a == "--resolution" && val(&v)) { spec["resolution"] = v.toInt(); continue; }
        if (a == "--axis" && val(&v)) { spec["axis"] = v; continue; }
        if (a == "--keep" && val(&v)) { spec["keep"] = v; continue; }
        if (a == "--falloff" && val(&v)) { spec["falloff"] = v; continue; }
        if (a == "--mirror-axis" && val(&v)) { spec["mirror_axis"] = v; continue; }
        if (a == "--delta" && val(&v)) {
            QJsonArray d;
            for (const QString& p : v.split(',')) d.append(p.toDouble());
            spec["delta"] = d;
            continue;
        }
        if (a == "--mode" && val(&v)) { spec["mode"] = v; continue; }
        if (a == "--strength" && val(&v)) { spec["strength"] = v.toDouble(); continue; }
        if (a == "--angle" && val(&v)) { spec["angle"] = v.toDouble(); continue; }
        if (a == "--weight" && val(&v)) { spec["weight"] = v; continue; }
        if (a == "--point" && val(&v)) {
            QJsonArray pt; for (const QString& p : v.split(',')) pt.append(p.toDouble());
            QJsonArray pts = spec.value("points").toArray(); pts.append(pt); spec["points"] = pts; continue;
        }
        if (a == "--normal" && val(&v)) {
            QJsonArray nv; for (const QString& p : v.split(',')) nv.append(p.toDouble());
            spec["normal"] = nv; continue;
        }
        if (a == "--no-fill") { spec["fill"] = false; continue; }
        if (a == "--individual") { spec["individual"] = true; continue; }
        if (a == "--open") { spec["closed"] = false; continue; }
        if (a == "--connected-only") { spec["connected_only"] = true; continue; }
        if (!a.startsWith('-') && in.isEmpty()) { in = a; continue; }
    }
    if (in.isEmpty() || out.isEmpty() || !spec.contains("op")) { usage(); return 2; }

    QString err;
    Ogre::Entity* e = MapBakerCLI::loadNewEntity(in, &err);
    if (!e) { CLIPipeline::writeCliError(err + "\n"); return 1; }
    SentryReporter::addBreadcrumb("mesh.modeling.cli", spec.value("op").toString());
    SceneOps::Plan plan = ModelingScene::planOp(e, spec);
    if (!plan.ok) { CLIPipeline::writeCliError(QStringLiteral("Error: %1\n").arg(plan.error)); return 1; }
    const std::string name = e->getName();
    if (!SceneOps::applyPlan(plan)) { CLIPipeline::writeCliError(QStringLiteral("Error: could not apply the result\n")); return 1; }
    Ogre::Entity* res = SceneOps::findEntity(name);
    Ogre::SceneNode* node = res ? res->getParentSceneNode() : nullptr;
    if (!node || MeshImporterExporter::exporter(node, QFileInfo(out).absoluteFilePath(), CLIPipeline::formatForExtension(out)) != 0) {
        CLIPipeline::writeCliError(QStringLiteral("Error: export to %1 failed\n").arg(out));
        return 1;
    }
    if (!plan.warning.isEmpty()) CLIPipeline::writeCliError(QStringLiteral("Warning: %1\n").arg(plan.warning));
    CLIPipeline::writeOutput(QStringLiteral("%1 applied; wrote %2\n").arg(spec.value("op").toString(), out));
    return 0;
}

} // namespace ModelingCLI
