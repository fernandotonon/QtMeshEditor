/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#include "TextCLI.h"

#include "CLIPipeline.h"
#include "EditableMesh.h"
#include "Manager.h"
#include "MeshImporterExporter.h"
#include "SentryReporter.h"
#include "TextMesh.h"

#include <QFileInfo>

namespace TextCLI {

namespace {
void usage()
{
    CLIPipeline::writeCliError(QStringLiteral(
        "Usage: qtmesh text \"<text>\" -o <out> [--font FAMILY] [--size 1] [--depth 0.2] [--no-center] [--material NAME]\n"
        "  Extrudes the glyph outlines of a system font into a closed solid facing +Z. Use \\n in the text for new lines.\n"));
}
} // namespace

int run(int argc, char* argv[])
{
    QString text, out, font, material;
    float size = 1.0f;
    TextMesh::ExtrudeOptions eo;
    eo.center = true;
    for (int i = 1; i < argc; ++i) {
        const QString a(argv[i]);
        auto val = [&](QString* d) { if (i + 1 < argc) { *d = QString(argv[++i]); return true; } return false; };
        QString v;
        if (i == 1 && (a == "text" || a == "--cli")) continue;
        if (i == 2 && a == "text" && QString(argv[1]) == QLatin1String("--cli")) continue;
        if (a == "-o" || a == "--output") { val(&out); continue; }
        if (a == "--font") { val(&font); continue; }
        if (a == "--material") { val(&material); continue; }
        if (a == "--size" && val(&v)) { size = v.toFloat(); continue; }
        if (a == "--depth" && val(&v)) { eo.depth = v.toFloat(); continue; }
        if (a == "--no-center") { eo.center = false; continue; }
        if (!a.startsWith('-') && text.isEmpty()) { text = a; continue; }
    }
    text.replace(QStringLiteral("\\n"), QStringLiteral("\n"));
    if (text.trimmed().isEmpty() || out.isEmpty()) { usage(); return 2; }
    if (!(size > 0.0f) || !(eo.depth > 0.0f)) { CLIPipeline::writeCliError(QStringLiteral("Error: --size and --depth must be > 0\n")); return 2; }

    const TextMesh::MeshResult r = TextMesh::textToMesh(text, font, size, eo);
    if (!r.ok()) { CLIPipeline::writeCliError(QStringLiteral("Error: %1\n").arg(r.error)); return 1; }
    if (!CLIPipeline::initOgreHeadless()) { CLIPipeline::writeCliError(QStringLiteral("Error: could not initialise the renderer\n")); return 1; }
    SentryReporter::addBreadcrumb("mesh.text.cli", QStringLiteral("chars=%1").arg(text.size()));

    EditableMesh em;
    EditableSubMesh sm = r.mesh;
    sm.materialName = material.toStdString();
    em.subMeshes().push_back(std::move(sm));
    Ogre::MeshPtr mesh = em.createNewMesh("Text_cli", /*recomputeNormals=*/false);
    if (!mesh) { CLIPipeline::writeCliError(QStringLiteral("Error: could not build the mesh\n")); return 1; }
    Manager* mgr = Manager::getSingleton();
    Ogre::SceneNode* node = mgr->addSceneNode(QStringLiteral("Text"));
    if (!node || !mgr->createEntity(node, mesh)) { CLIPipeline::writeCliError(QStringLiteral("Error: could not create the scene node\n")); return 1; }
    if (MeshImporterExporter::exporter(node, QFileInfo(out).absoluteFilePath(), CLIPipeline::formatForExtension(out)) != 0) {
        CLIPipeline::writeCliError(QStringLiteral("Error: export to %1 failed\n").arg(out));
        return 1;
    }
    CLIPipeline::writeOutput(QStringLiteral("Wrote %1 (%2 triangles)\n").arg(out).arg(r.mesh.triangles.size()));
    return 0;
}

} // namespace TextCLI
