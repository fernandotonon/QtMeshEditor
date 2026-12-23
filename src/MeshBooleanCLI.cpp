/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#include "MeshBooleanCLI.h"

#include "CLIPipeline.h"
#include "MapBakerCLI.h"
#include "MeshBooleanOps.h"
#include "MeshImporterExporter.h"
#include "SentryReporter.h"

#include <OgreEntity.h>
#include <OgreSceneNode.h>

#include <QFileInfo>

namespace MeshBooleanCLI {

int run(int argc, char* argv[])
{
    QString opArg, aPath, bPath, out;
    for (int i = 1; i < argc; ++i) {
        const QString a(argv[i]);
        if (a == "boolean" || a == "--cli") continue;
        if (a == "--op" && i + 1 < argc) { opArg = QString(argv[++i]); continue; }
        if ((a == "-o" || a == "--output") && i + 1 < argc) { out = QString(argv[++i]); continue; }
        if (!a.startsWith('-')) {
            if (!aPath.isEmpty() && !bPath.isEmpty()) {
                CLIPipeline::writeCliError(QStringLiteral("Error: boolean takes exactly two inputs, got an extra '%1'\n").arg(a));
                return 2;
            }
            (aPath.isEmpty() ? aPath : bPath) = a;
            continue;
        }
    }
    MeshBoolean::Op op;
    if (aPath.isEmpty() || bPath.isEmpty() || out.isEmpty() || !MeshBoolean::opFromId(opArg, &op)) {
        CLIPipeline::writeCliError(QStringLiteral(
            "Usage: qtmesh boolean --op union|difference|intersect <a> <b> -o <out>\n"
            "  The result replaces A's mesh (materials of both kept); B is the cutter for 'difference'.\n"));
        return 2;
    }
    if (!MeshBoolean::available()) {
        CLIPipeline::writeCliError(QStringLiteral("Error: this build has no boolean engine (rebuild with -DENABLE_MANIFOLD=ON)\n"));
        return 1;
    }
    QString err;
    Ogre::Entity* a = MapBakerCLI::loadNewEntity(aPath, &err);
    if (!a) { CLIPipeline::writeCliError(err + "\n"); return 1; }
    Ogre::Entity* b = MapBakerCLI::loadNewEntity(bPath, &err);
    if (!b) { CLIPipeline::writeCliError(err + "\n"); return 1; }
    SentryReporter::addBreadcrumb("mesh.boolean.cli", MeshBoolean::opId(op));
    SceneOps::Plan plan = MeshBooleanOps::plan(a, b, op);
    if (!plan.ok) { CLIPipeline::writeCliError(QStringLiteral("Error: %1\n").arg(plan.error)); return 1; }
    const std::string name = a->getName();
    if (!SceneOps::applyPlan(plan)) { CLIPipeline::writeCliError(QStringLiteral("Error: could not apply the result\n")); return 1; }
    Ogre::Entity* res = SceneOps::findEntity(name);
    Ogre::SceneNode* node = res ? res->getParentSceneNode() : nullptr;
    if (!node || MeshImporterExporter::exporter(node, QFileInfo(out).absoluteFilePath(),
                                                CLIPipeline::formatForExtension(out)) != 0) {
        CLIPipeline::writeCliError(QStringLiteral("Error: export to %1 failed\n").arg(out));
        return 1;
    }
    CLIPipeline::writeOutput(QStringLiteral("%1 of %2 and %3 written to %4\n").arg(MeshBoolean::opId(op), aPath, bPath, out));
    return 0;
}

} // namespace MeshBooleanCLI
